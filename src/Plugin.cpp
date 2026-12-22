#include "Plugin.h"
#include <juce_audio_formats/juce_audio_formats.h>
#include <map>
#include <set>

namespace
{
using namespace juce;
using namespace timing;
using Region = ARAPlaybackRegion;
int revisionNumber = 1;
uint64 nextID = 0;

struct Segment
{
    double start{}, duration{}, sourceStart{}, speed{};
    explicit Segment (const Region& r)
        : start (r.getStartInPlaybackTime()), duration (r.getDurationInPlaybackTime()),
          sourceStart (r.getStartInAudioModificationTime()),
          speed (duration > 0 ? r.getDurationInAudioModificationTime() / duration : 1) {}
    double sourceAt (double t) const { return sourceStart + (t - start) * speed; }
};

struct GuidePart : Segment
{
    uint64 id;
    std::shared_ptr<const Track> frames;
    GuidePart (const Region& r, uint64 uid, std::shared_ptr<const Track> data)
        : Segment (r), id (uid), frames (std::move (data)) {}
};
struct Guide
{
    String name;
    std::vector<GuidePart> parts;
};
// A deliberate copy between instances. No host objects or raw audio are shared.
std::shared_ptr<const Guide> clipboard;

struct Recording
{
    Audio audio;
    Track frames;
    std::atomic<bool> loaded{}, analysed{};
    bool failed{};
};
struct Source final : ARAAudioSource
{
    using ARAAudioSource::ARAAudioSource;
    std::shared_ptr<Recording> recording;
    std::shared_ptr<ARAAudioSourceReader> reader;
};

struct Edit
{
    Map map;
    String name;
    int strength = 90, range = 150;
};
struct Render
{
    Edit edit;
    Audio audio;
    std::atomic<bool> done{};
    bool failed{};
};
enum class Match { pending, aligned, missed, failed };
struct Modification final : ARAAudioModification
{
    using ARAAudioModification::ARAAudioModification;
    const uint64 id = ++nextID;
    std::shared_ptr<Render> current, pending;
    uint64 requestID{};
    Match match = Match::pending;
    Source& source() const { return *getAudioSource<Source>(); }
};
Modification& mod (const Region& r) { return *r.getAudioModification<Modification>(); }

String nameOf (const Region& r)
{
    const char* text = r.getEffectiveName();
    if (text == nullptr || *text == 0) text = mod (r).source().getName();
    return text != nullptr && *text != 0 ? String::fromUTF8 (text) : "Vocal";
}

struct Entry : Segment
{
    std::shared_ptr<Recording> dry;
    std::shared_ptr<Render> wet;
    explicit Entry (const Region& r) : Segment (r), dry (mod (r).source().recording), wet (mod (r).current) {}
};
using Timeline = std::vector<Entry>;

class Controller;
class Player final : public ARAPlaybackRenderer
{
public:
    explicit Player (Controller&);
    ~Player() override;
    void rebuild();
    void didAddPlaybackRegion (ARA::PlugIn::PlaybackRegion*) noexcept override { rebuild(); }
    void didRemovePlaybackRegion (ARA::PlugIn::PlaybackRegion*) noexcept override { rebuild(); }
    void prepareToPlay (double sr, int, int, AudioProcessor::ProcessingPrecision, AlwaysNonRealtime) override
    {
        rate = sr;
        reset();
    }
    void reset() override { lastEnd = std::numeric_limits<int64>::min(); }
    bool processBlock (AudioBuffer<float>&, AudioProcessor::Realtime, const AudioPlayHead::PositionInfo&) noexcept override;
    using ARAPlaybackRenderer::processBlock;
    std::atomic<bool> original{};
private:
    Controller& controller;
    double rate = 48000;
    int64 lastEnd = 0;
    bool wasOriginal{};
    std::atomic<bool> reading{};
    std::atomic<const Timeline*> active{}, last{};
    std::vector<std::unique_ptr<Timeline>> owned;
};

void match (Edit& edit, const Track& backing, const std::vector<Segment>& sections, const Guide& guide)
{
    Track ref (backing.size());
    std::vector<std::pair<int, int>> overlaps;
    for (const auto& s : sections)
    {
        if (s.speed <= 0) continue;
        for (const auto& g : guide.parts)
        {
            const double begin = std::max (s.start, g.start);
            const double end = std::min (s.start + s.duration, g.start + g.duration);
            if (begin >= end) continue;
            const int first = std::max (0, roundToInt (s.sourceAt (begin) * fps));
            const int limit = std::min ((int) ref.size(), roundToInt (s.sourceAt (end) * fps));
            if (first < limit) overlaps.emplace_back (first, limit);
            for (int i = first; i < limit; ++i)
            {
                const double time = s.start + (i / (double) fps - s.sourceStart) / s.speed;
                const int j = roundToInt (g.sourceAt (time) * fps);
                if (isPositiveAndBelow (j, (int) g.frames->size()))
                {
                    auto& f = ref[(size_t) i];
                    const auto& candidate = (*g.frames)[(size_t) j];
                    if (candidate.level > f.level) f = candidate;
                }
            }
        }
    }
    // Pin each common interval independently. A trimmed region must never
    // pull in a different phrase from the unused part of the recording.
    std::sort (overlaps.begin(), overlaps.end());
    for (size_t i = 0; i < overlaps.size(); ++i)
    {
        auto [first, limit] = overlaps[i];
        while (i + 1 < overlaps.size() && overlaps[i + 1].first < limit)
            limit = std::max (limit, overlaps[++i].second);
        const auto matched = timing::align (std::span (ref).subspan ((size_t) first, (size_t) (limit - first)),
                                           std::span (backing).subspan ((size_t) first, (size_t) (limit - first)), edit.range);
        if (matched.empty()) continue;
        if (edit.map.empty()) edit.map.resize (backing.size());
        std::copy (matched.begin(), matched.end(), edit.map.begin() + first);
    }
}

class Controller final : public ARADocumentControllerSpecialisation, private Timer
{
public:
    using ARADocumentControllerSpecialisation::ARADocumentControllerSpecialisation;
    ~Controller() override
    {
        stopTimer();
        pool.removeAllJobs (false, -1);
    }
    static Controller& of (const Region& r)
    {
        return *getSpecialisedDocumentController<Controller> (r.getDocumentController());
    }
    std::set<Player*> players;
    void refresh()
    {
        ++revisionNumber;
        for (auto* p : players) p->rebuild();
    }
    void change (Modification& m, std::shared_ptr<Render> result)
    {
        m.pending.reset();
        m.current = std::move (result);
        if (! m.current) m.requestID = 0;
        refresh();
        m.notifyContentChanged (ARAContentUpdateScopes::samplesAreAffected(), true);
        for (auto* r : m.getPlaybackRegions())
            r->notifyContentChanged (ARAContentUpdateScopes::samplesAreAffected(), true);
    }
    void request (uint64 id, Modification& m, Edit edit, std::vector<Segment> sections, std::shared_ptr<const Guide> guide)
    {
        m.pending = std::make_shared<Render>();
        m.pending->edit = std::move (edit);
        m.requestID = id;
        m.match = Match::pending;
        render (m.source().recording, m.pending, std::move (sections), std::move (guide));
        ++revisionNumber;
    }

private:
    ThreadPool pool { 1 };
    std::map<const Modification*, Edit> deferred;

    void render (std::shared_ptr<Recording> rec, std::shared_ptr<Render> result,
                 std::vector<Segment> regions = {}, std::shared_ptr<const Guide> guide = {})
    {
        pool.addJob ([rec, result, sections = std::move (regions), guide]
        {
            if (result.use_count() > 1 && ! rec->failed)
            {
                try
                {
                    ScopedNoDenormals noDenormals;
                    auto& edit = result->edit;
                    if (guide) match (edit, rec->frames, sections, *guide);
                    if (! edit.map.empty() && edit.strength > 0)
                        result->audio = timing::apply (rec->audio, edit.map, (float) edit.strength / 100);
                }
                catch (...) { result->failed = true; }
            }
            result->done.store (true);
            result->done.notify_all();
        });
        startTimer (40);
    }

    void load (Source& s)
    {
        if (s.recording || ! s.isSampleAccessEnabled()) return;
        auto rec = s.recording = std::make_shared<Recording>();
        s.reader = std::make_shared<ARAAudioSourceReader> (&s);
        pool.addJob ([rec, reader = s.reader]
        {
            try
            {
                const auto n = reader->lengthInSamples;
                auto& a = rec->audio;
                a.rate = reader->sampleRate;
                rec->failed = n <= 0 || n > 200000000 || a.rate < 8000 || a.rate > 384000
                              || reader->numChannels < 1 || reader->numChannels > 2;
                if (! rec->failed)
                {
                    a.channels.resize (reader->numChannels);
                    for (auto& c : a.channels) c.resize ((size_t) n);
                    float* channels[2] { a.channels.front().data(), a.channels.back().data() };
                    AudioBuffer<float> dest (channels, (int) a.channels.size(), (int) n);
                    for (int i = 0; i < n; i += 32768)
                        if (! reader->read (&dest, i, std::min (32768, (int) n - i), i, true, true))
                        {
                            rec->failed = true;
                            break;
                        }
                }
            }
            catch (...) { rec->failed = true; }
            rec->loaded.store (true);
            rec->loaded.notify_all();
            if (! rec->failed)
                try
                {
                    ScopedNoDenormals noDenormals;
                    rec->frames = analyse (rec->audio);
                }
                catch (...) {}
            rec->analysed.store (true);
        });
        for (auto* m : s.getAudioModifications<Modification>())
            if (auto it = deferred.find (m); it != deferred.end())
            {
                restore (*m, std::move (it->second));
                deferred.erase (it);
            }
        startTimer (40);
        refresh();
    }
    void restore (Modification& m, Edit edit)
    {
        m.pending.reset();
        m.current.reset();
        m.requestID = 0;
        if (edit.map.empty()) return;
        if (auto rec = m.source().recording)
        {
            m.current = std::make_shared<Render>();
            m.current->edit = std::move (edit);
            render (rec, m.current);
        }
        else deferred[&m] = std::move (edit);
    }
    void timerCallback() override
    {
        bool waiting = false;
        for (auto* s : getDocument()->getAudioSources<Source>())
        {
            if (s->reader)
            {
                if (s->recording->analysed && s->reader.use_count() == 1)
                {
                    s->reader.reset();
                    ++revisionNumber;
                }
                else waiting = true;
            }
            for (auto* m : s->getAudioModifications<Modification>())
            {
                if (m->current && ! m->current->done) waiting = true;
                if (! m->pending) continue;
                if (! m->pending->done) { waiting = true; continue; }
                auto result = std::move (m->pending);
                if (result->failed) m->match = Match::failed;
                else if (result->edit.map.empty()) m->match = Match::missed;
                else
                {
                    m->match = Match::aligned;
                    change (*m, std::move (result));
                }
                ++revisionNumber;
            }
        }
        if (! waiting) { stopTimer(); ++revisionNumber; }
    }
    void invalidate (Source& s)
    {
        if (s.reader) s.reader->invalidate();
        s.reader.reset();
        s.recording.reset();
        for (auto* m : s.getAudioModifications<Modification>())
        {
            m->pending.reset();
            m->current.reset();
            m->requestID = 0;
            deferred.erase (m);
        }
    }
    void didEndEditing (ARADocument* d) override
    {
        for (auto* s : d->getAudioSources<Source>()) load (*s);
        refresh();
    }
    void didEnableAudioSourceSamplesAccess (ARAAudioSource* src, bool on) override
    {
        auto& s = *static_cast<Source*> (src);
        if (on)
        {
            if (s.recording && s.recording->loaded && s.recording->failed) invalidate (s);
            load (s);
        }
    }
    void doUpdateAudioSourceContent (ARAAudioSource* src, ARAContentUpdateScopes scope) override
    {
        if (scope.affectSamples()) invalidate (*static_cast<Source*> (src));
    }
    void willUpdateAudioSourceProperties (ARAAudioSource* src, ARAAudioSource::PropertiesPtr next) override
    {
        if (src->getSampleCount() != next->sampleCount || src->getChannelCount() != next->channelCount
            || ! approximatelyEqual (src->getSampleRate(), next->sampleRate)) invalidate (*static_cast<Source*> (src));
    }
    void willDestroyAudioModification (ARAAudioModification* m) override { deferred.erase (static_cast<Modification*> (m)); }
    ARAAudioSource* doCreateAudioSource (ARADocument* d, ARA::ARAAudioSourceHostRef h) noexcept override
    {
        return new Source (d, h);
    }
    ARAAudioModification* doCreateAudioModification (ARAAudioSource* s, ARA::ARAAudioModificationHostRef h,
                                                     const ARAAudioModification* clone) noexcept override
    {
        auto* m = new Modification (s, h, clone);
        if (auto* other = static_cast<const Modification*> (clone))
        {
            m->current = other->current;
            if (auto it = deferred.find (other); it != deferred.end()) deferred[m] = it->second;
        }
        return m;
    }
    ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override { return new Player (*this); }
    bool doStoreObjectsToStream (ARAOutputStream& out, const ARAStoreObjectsFilter* filter) noexcept override
    {
        const auto& mods = filter->getAudioModificationsToStore<Modification>();
        if (! out.writeInt (1) || ! out.writeInt ((int) mods.size())) return false;
        for (auto* m : mods)
        {
            const Edit empty;
            const auto& e = m->current ? m->current->edit : deferred.count (m) ? deferred.at (m) : empty;
            if (! out.writeString (m->getPersistentID()) || ! out.writeString (e.name)
                || ! out.writeInt (e.strength) || ! out.writeInt (e.range) || ! out.writeInt ((int) e.map.size())
                || (! e.map.empty() && ! out.write (e.map.data(), e.map.size() * sizeof (float)))) return false;
        }
        return true;
    }
    bool doRestoreObjectsFromStream (ARAInputStream& in, const ARARestoreObjectsFilter* filter) noexcept override
    {
        if (in.readInt() != 1) return false;
        const int count = in.readInt();
        if (count < 0 || count > 100000) return false;
        for (int i = 0; i < count; ++i)
        {
            const auto id = in.readString();
            Edit e;
            e.name = in.readString();
            e.strength = std::clamp (in.readInt(), 0, 100);
            e.range = std::clamp (in.readInt(), 20, 500);
            const int n = in.readInt();
            if (n < 0 || n > 5000000 || in.failed() || in.getNumBytesRemaining() < n * 4) return false;
            e.map.resize ((size_t) n);
            if (n && in.read (e.map.data(), n * 4) != n * 4) return false;
            for (float v : e.map) if (! std::isfinite (v) || std::abs (v) > 101) return false;
            if (auto* m = filter->getAudioModificationToRestoreStateWithID<Modification> (id.toRawUTF8()))
            {
                deferred.erase (m);
                restore (*m, std::move (e));
            }
        }
        refresh();
        return ! in.failed();
    }
};

struct Sinc
{
    static constexpr int taps = 32, phases = 512;
    float table[phases + 1][taps]{};
    explicit Sinc (double cutoff)
    {
        for (int p = 0; p <= phases; ++p)
        {
            double total = 0;
            for (int i = 0; i < taps; ++i)
            {
                double x = i - (taps / 2 - 1) - p / (double) phases;
                double a = MathConstants<double>::pi * x;
                double w = 0.42 + 0.5 * std::cos (a / 16) + 0.08 * std::cos (a / 8);
                double v = w * (std::abs (a) < 1.e-10 ? cutoff : std::sin (a * cutoff) / a);
                table[p][i] = (float) v;
                total += v;
            }
            for (float& v : table[p]) v /= (float) total;
        }
    }
    float read (const std::vector<float>& data, double pos) const noexcept
    {
        const int base = (int) pos;
        const int i = base - (taps / 2 - 1);
        const auto* kernel = table[roundToInt ((pos - base) * phases)];
        if (i >= 0 && i + taps <= (int) data.size())
        {
            float sum = 0;
            for (int j = 0; j < taps; ++j) sum += data[(size_t) (i + j)] * kernel[j];
            return sum;
        }
        float sum = 0;
        for (int j = 0; j < taps; ++j)
            if (isPositiveAndBelow (i + j, (int) data.size())) sum += data[(size_t) (i + j)] * kernel[j];
        return sum;
    }
};
const Sinc unity (1), down48 (44100. / 48000), half (0.5), quarter (0.25);

Player::Player (Controller& c) : ARAPlaybackRenderer (c.getDocumentController()), controller (c)
{
    controller.players.insert (this);
    rebuild();
}
Player::~Player() { controller.players.erase (this); }

void Player::rebuild()
{
    auto plan = std::make_unique<Timeline>();
    for (auto* r : getPlaybackRegions()) plan->emplace_back (*r);
    const auto* next = plan.get();
    owned.push_back (std::move (plan));
    active.store (next);
    // Keep the previous block's plan for a crossfade. Only the model thread
    // releases recordings, and only after the audio thread stops reading them.
    if (! reading.load())
    {
        const auto* keep = last.load();
        std::erase_if (owned, [=] (const auto& p) { return p.get() != next && p.get() != keep; });
    }
    ++revisionNumber;
}

bool Player::processBlock (AudioBuffer<float>& buffer, AudioProcessor::Realtime mode,
                           const AudioPlayHead::PositionInfo& pos) noexcept
{
    buffer.clear();
    if (! pos.getIsPlaying()) { reset(); return true; }
    const auto begin = pos.getTimeInSamples().orFallback (std::llround (pos.getTimeInSeconds().orFallback (0.) * rate));
    const int count = buffer.getNumSamples();
    if (count == 0) return true;
    reading.store (true);
    const auto* now = active.load();
    const auto* prev = last.load();
    const bool dry = original.load();
    const int fade = begin == lastEnd && prev && (prev != now || dry != wasOriginal)
                   ? std::min (count, (int) (rate * 0.005)) : 0;
    const auto mix = [&] (const Timeline& plan, bool bypass, bool fadingOut)
    {
        for (const auto& clip : plan)
        {
            const int limit = fadingOut ? fade : count;
            if (! clip.dry || clip.start * rate >= (double) (begin + limit)
                || (clip.start + clip.duration) * rate <= (double) begin) continue;
            const int from = (int) std::clamp<int64> (std::llround (clip.start * rate) - begin, 0, limit);
            const int end = (int) std::clamp<int64> (std::llround ((clip.start + clip.duration) * rate) - begin, from, limit);
            if (mode == AudioProcessor::Realtime::no)
            {
                clip.dry->loaded.wait (false);
                if (clip.wet && ! bypass) clip.wet->done.wait (false);
            }
            if (! clip.dry->loaded || clip.dry->failed) continue;
            const auto& audio = ! bypass && clip.wet && clip.wet->done && clip.wet->audio.size()
                              ? clip.wet->audio : clip.dry->audio;
            const auto step = clip.speed * audio.rate / rate;
            const double start = clip.sourceAt ((double) (begin + from) / rate) * audio.rate;
            const bool direct = std::abs (step - 1.) < 1.e-10 && std::abs (start - std::round (start)) < 1.e-5;
            const auto& kernel = step < 1.001 ? unity : step < 1.15 ? down48 : step < 2.2 ? half : quarter;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {
                const auto& samples = audio.channels[std::min ((size_t) ch, audio.channels.size() - 1)];
                const bool mono = buffer.getNumChannels() == 1 && audio.channels.size() == 2;
                auto* dst = buffer.getWritePointer (ch);
                if (direct && ! mono && ! fade && start >= 0 && std::round (start) + end - from <= audio.size())
                {
                    FloatVectorOperations::add (dst + from, samples.data() + roundToInt (start), end - from);
                    continue;
                }
                for (int i = from; i < end; ++i)
                {
                    const double p = start + (i - from) * step;
                    if (p < -0.00001 || p >= audio.size()) continue;
                    auto read = [&] (const auto& c)
                    {
                        return direct ? c[(size_t) std::min (audio.size() - 1, roundToInt (p))]
                                      : kernel.read (c, std::max (0., p));
                    };
                    const float x = mono ? 0.5f * (read (samples) + read (audio.channels.back())) : read (samples);
                    const float w = i < fade ? (float) i / (float) fade : 1.f;
                    dst[i] += x * (fadingOut ? 1.f - w : w);
                }
            }
        }
    };
    if (fade) mix (*prev, wasOriginal, true);
    mix (*now, dry, false);
    last.store (now);
    reading.store (false);
    wasOriginal = dry;
    lastEnd = begin + count;
    return true;
}
}

using namespace juce;
AlignProcessor::AlignProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", AudioChannelSet::stereo(), true)) {}
bool AlignProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    auto out = l.getMainOutputChannelSet();
    return (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo()) && out == l.getMainInputChannelSet();
}
void AlignProcessor::prepareToPlay (double sr, int block)
{
    prepareToPlayForARA (sr, block, getMainBusNumOutputChannels(), getProcessingPrecision());
}
void AlignProcessor::processBlock (AudioBuffer<float>& b, MidiBuffer&)
{
    ScopedNoDenormals noDenormals;
    if (auto* head = getPlayHead())
    {
        if (auto p = head->getPosition())
        {
            seconds.store (p->getIsPlaying() ? p->getTimeInSeconds().orFallback (
                (double) p->getTimeInSamples().orFallback (0) / getSampleRate()) : -1.);
            processBlockForARA (b, isRealtime(), *p);
        }
    }
}
void AlignProcessor::getStateInformation (MemoryBlock& b)
{
    MemoryOutputStream out (b, false);
    out.writeInt (strength);
    out.writeInt (range);
}
void AlignProcessor::setStateInformation (const void* data, int bytes)
{
    if (bytes != 8) return;
    MemoryInputStream in (data, (size_t) bytes, false);
    strength = jlimit (0, 100, in.readInt());
    range = jlimit (20, 500, in.readInt());
}

void AlignProcessor::updateTrackProperties (const TrackProperties& properties)
{
    const auto name = properties.name.value_or (String()).trim();
    if (name != trackName)
    {
        trackName = name;
        ++revisionNumber;
    }
}

std::vector<Region*> AlignProcessor::regions() const
{
    std::vector<Region*> all;
    if (auto* p = getPlaybackRenderer()) all = p->getPlaybackRegions();
    if (all.empty())
        if (auto* v = getEditorView(); v && v->getDocumentController()->getDocument())
            for (auto* seq : v->getDocumentController()->getDocument<ARADocument>()->getRegionSequences())
                for (auto* r : seq->getPlaybackRegions()) all.push_back (r);
    std::stable_sort (all.begin(), all.end(), [] (auto* a, auto* b) { return a->getStartInPlaybackTime() < b->getStartInPlaybackTime(); });
    // A shared ARA document can list several tracks. Prefer this instance's
    // track for the default item, keeping all other items available by name.
    if (! trackName.isEmpty())
        std::stable_partition (all.begin(), all.end(), [&] (const Region* r)
        {
            auto* sequence = r->getRegionSequence();
            if (! sequence) return false;
            const char* name = sequence->getName();
            return name && trackName.equalsIgnoreCase (String::fromUTF8 (name).trim());
        });
    return all;
}
static std::vector<Region*> selectItems (std::vector<Region*> all, int choice)
{
    if (choice == 0) return all;
    if (! isPositiveAndBelow (choice - 1, (int) all.size())) return {};
    all.front() = all[(size_t) choice - 1];
    all.resize (1);
    return all;
}

int AlignProcessor::revision() const { return revisionNumber; }

View AlignProcessor::view (int choice) const
{
    View v;
    v.strength = strength;
    v.range = range;
    auto all = regions();
    bool matched = false, missed = false, failed = false, kept = false, pending = false;
    for (auto* r : all)
    {
        v.clips.add (nameOf (*r) + "  " + String (r->getStartInPlaybackTime(), 2) + " s");
        const auto& m = mod (*r);
        if (! lastRequest || m.requestID != lastRequest) continue;
        switch (m.match)
        {
            case Match::pending: pending = true; break;
            case Match::aligned: matched = true; break;
            case Match::missed:  missed = true; kept |= m.current != nullptr; break;
            case Match::failed:  failed = true; break;
        }
    }
    // Announce the whole request once, even if the user has since changed items.
    if (! pending)
    {
        if (matched)
            v.completion = failed ? "Vocals aligned. Some items failed."
                         : missed ? "Vocals aligned. Some items had no match." : "Vocals aligned";
        else if (failed) v.completion = "Alignment failed.";
        else if (missed) v.completion = kept ? "No new match. Previous alignment kept." : "No matching vocals.";
    }
    const auto selected = selectItems (std::move (all), choice);
    if (selected.empty())
    {
        v.error = isBoundToARA() ? "No ARA items." : "ARA is unavailable.";
        return v;
    }
    v.vocal = selected.size() == 1 ? nameOf (*selected.front()) : String ((int) selected.size()) + " items";
    v.start = selected.front()->getStartInPlaybackTime();
    for (auto* r : selected) v.start = std::min (v.start, r->getStartInPlaybackTime());
    for (auto* r : selected) v.duration = std::max (v.duration, r->getStartInPlaybackTime() + r->getDurationInPlaybackTime() - v.start);
    bool ready = true, hasTarget = false;
    auto plot = [&] (auto& peaks, const Track& track, const Segment& s, const Edit* edit)
    {
        if (v.duration <= 0 || s.speed <= 0 || track.empty()) return;
        const int first = std::max (0, roundToInt (s.sourceStart * fps));
        const int end = std::min ((int) track.size(), roundToInt ((s.sourceStart + s.duration * s.speed) * fps));
        for (int i = first; i < end; ++i)
        {
            int j = i;
            if (edit && (size_t) i < edit->map.size()) j += roundToInt (edit->map[(size_t) i] * (float) edit->strength / 100);
            if (! isPositiveAndBelow (j, (int) track.size())) continue;
            const double t = s.start + (i / (double) fps - s.sourceStart) / s.speed;
            const int col = (int) ((t - v.start) * (double) peaks.size() / v.duration);
            if (isPositiveAndBelow (col, (int) peaks.size()))
                peaks[(size_t) col] = std::max (peaks[(size_t) col], track[(size_t) j].peak);
        }
    };
    if (clipboard)
    {
        v.guide = clipboard->name;
        for (auto& g : clipboard->parts) plot (v.reference, *g.frames, g, nullptr);
    }
    for (auto* r : selected)
    {
        const auto& m = mod (*r);
        if (clipboard && std::none_of (clipboard->parts.begin(), clipboard->parts.end(),
                                      [&] (const auto& g) { return g.id == m.id; })) hasTarget = true;
        const auto& rec = m.source().recording;
        if (! rec || ! rec->analysed)
        {
            ready = false;
            if (rec) v.progress = L"Reading vocals\u2026";
            else v.error = "Audio unavailable.";
            continue;
        }
        if (rec->failed || rec->frames.empty()) { v.error = "Could not read audio."; ready = false; continue; }
        if (m.pending || (m.current && ! m.current->done)) { v.aligning = true; ready = false; }
        if (lastRequest && m.requestID == lastRequest && (! matched || failed) && v.error.isEmpty())
            v.error = v.completion;
        if (m.current)
        {
            v.edited = true;
            v.appliedGuide = m.current->edit.name;
            if (m.current->done && m.current->failed) v.error = "Alignment failed.";
        }
        plot (v.original, rec->frames, Segment (*r), nullptr);
        plot (v.aligned, rec->frames, Segment (*r), m.current ? &m.current->edit : nullptr);
    }
    if (v.aligning || pending) v.progress = L"Aligning\u2026";
    v.canCopy = ready && ! pending;
    v.canAlign = ready && ! pending && hasTarget;
    return v;
}

String AlignProcessor::copyGuide (int choice)
{
    auto selection = selectItems (regions(), choice);
    if (selection.empty()) return "No ARA items.";
    auto g = std::make_shared<Guide>();
    g->name = nameOf (*selection.front());
    if (selection.size() > 1) g->name += " + " + String ((int) selection.size() - 1);
    std::map<const Recording*, std::shared_ptr<const Track>> tracks;
    for (auto* r : selection)
    {
        const auto& m = mod (*r);
        const auto& rec = m.source().recording;
        if (! rec || ! rec->analysed || rec->frames.empty()) return "Audio unavailable.";
        auto& snapshot = tracks[rec.get()];
        if (! snapshot) snapshot = std::make_shared<const Track> (rec->frames);
        g->parts.emplace_back (*r, m.id, snapshot);
    }
    lastRequest = 0;
    clipboard = g;
    ++revisionNumber;
    return {};
}

String AlignProcessor::align (int choice, int amount, int span)
{
    if (! clipboard) return "No guide.";
    auto selected = selectItems (regions(), choice);
    std::map<Modification*, std::vector<Segment>> groups;
    for (auto* r : selected)
    {
        auto& m = mod (*r);
        const auto& rec = m.source().recording;
        if (! rec || ! rec->analysed || rec->frames.empty()) return "Audio unavailable.";
        if (std::any_of (clipboard->parts.begin(), clipboard->parts.end(),
                         [&] (const auto& g) { return g.id == m.id; })) continue;
        groups[&m].emplace_back (*r);
    }
    if (groups.empty()) return "No backing vocals.";
    auto& controller = Controller::of (*selected.front());
    lastRequest = ++nextID;
    for (auto& [m, segments] : groups)
        controller.request (lastRequest, *m, {{}, clipboard->name, amount, span}, std::move (segments), clipboard);
    audition (false);
    return {};
}
void AlignProcessor::clear (int choice)
{
    lastRequest = 0;
    for (auto* r : selectItems (regions(), choice))
        if (auto& m = mod (*r); m.current || m.pending) Controller::of (*r).change (m, {});
    audition (false);
}
void AlignProcessor::audition (bool value)
{
    auditioning = value;
    if (auto* p = dynamic_cast<Player*> (getPlaybackRenderer())) p->original = value;
}
AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AlignProcessor(); }
const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return ARADocumentControllerSpecialisation::createARAFactory<Controller>();
}
