#pragma once

namespace announcements
{
bool speakWithNvda (const wchar_t* text);
bool notifyUIAutomation (void* nativeElement, const wchar_t* text);
}
