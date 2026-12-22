#include "Timing.h"
#include <cmath>
#include <cstdio>
#include <numeric>
#include <cstdlib>

using namespace timing;

static void check (bool ok, const char* message)
{
    if (! ok) { std::fprintf (stderr, "%s\n", message); std::exit (1); }
}

int main()
{
    for (int rate : {44100, 48000, 96000})
    {
        Audio guide { (double) rate, {std::vector<float> (rate * 4)} };
        auto backing = guide;
        for (int j = 0; j < 6; ++j)
        {
            int position = rate * (4 + 5 * j) / 10;
            int shift = (j % 2 ? 72 : -48) * rate / 1000;
            for (int i = 0; i < rate / 4; ++i)
            {
                double t = (double) i / rate;
                double env = std::min (1., t * 180) * std::exp (-12 * t);
                guide.channels[0][position + i] = (float) (env * std::sin (1382 * t));
                backing.channels[0][position + shift + i] = (float) (env * std::sin (1742 * t));
            }
        }
        backing.channels.push_back (backing.channels[0]);
        for (float& x : backing.channels[1]) x *= -0.5f;
        const auto ref = analyse (guide), dub = analyse (backing);
        const auto map = align (ref, dub, 150);
        check (! map.empty(), "No alignment");
        auto wet = timing::apply (backing, map, 1);
        check (wet.size() == backing.size(), "Duration changed");
        check (timing::apply (backing, map, 0).channels == backing.channels, "Zero strength changed audio");
        check (timing::apply (backing, align (dub, dub, 200), 1).channels == backing.channels, "Identity changed audio");
        for (int i = 0; i < wet.size(); ++i)
            check (wet.channels[0][i] == -2 * wet.channels[1][i], "Stereo image changed");
        const auto result = analyse (wet);
        for (int j = 0; j < 6; ++j)
        {
            int p = (4 + 5 * j) * fps / 10, onset = p - 25;
            while (onset < p + 25 && result[onset].peak < 0.3f) ++onset;
            std::printf ("%d Hz, syllable %d, error %d ms\n", rate, j + 1, (onset - p) * 5);
            check (std::abs (onset - p) <= 3, "Missed onset");
            int crossings = 0;
            for (int i = (p + 3) * rate / fps; i < (p + 39) * rate / fps; ++i)
                crossings += wet.channels[0][i] <= 0 && wet.channels[0][i + 1] > 0;
            check (std::abs (crossings - 50) <= 2, "Pitch changed");
        }
        check (align (Track (ref.size()), dub, 250).empty(), "Matched silence");
    }
}
