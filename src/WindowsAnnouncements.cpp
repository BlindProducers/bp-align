#include "WindowsAnnouncements.h"
#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <oleauto.h>
#include <uiautomation.h>
#include "nvdaController.h"
#include <cstdlib>
#include <string>

// Entry points required by the generated RPC client. BP Align only sends plain text.
void* __RPC_USER midl_user_allocate (size_t size) { return std::malloc (size); }
void __RPC_USER midl_user_free (void* p) { std::free (p); }
error_status_t __stdcall nvdaController_onSsmlMarkReached (const wchar_t*) { return ERROR_CALL_NOT_IMPLEMENTED; }

namespace announcements
{
bool speakWithNvda (const wchar_t* text)
{
    DWORD session = 0;
    wchar_t desktop[256] {};
    if (! ProcessIdToSessionId (GetCurrentProcessId(), &session)
        || ! GetUserObjectInformationW (GetThreadDesktop (GetCurrentThreadId()), UOI_NAME,
                                       desktop, sizeof (desktop), nullptr))
        return false;

    // The controller stub shares a binding across instances. Only the JUCE message
    // thread calls it, and each announcement can reconnect after NVDA restarts.
    auto endpoint = L"ncalrpc:[NvdaCtlr." + std::to_wstring (session) + L"." + desktop + L"]";
    auto& binding = nvdaControllerBindingHandle;
    if (RpcBindingFromStringBindingW (reinterpret_cast<RPC_WSTR> (endpoint.data()), &binding) != RPC_S_OK)
        return false;

    RpcBindingSetOption (binding, RPC_C_OPT_CALL_TIMEOUT, 250);
    const bool spoken = nvdaController_speakText (text) == ERROR_SUCCESS;
    if (spoken) nvdaController_brailleMessage (text);
    RpcBindingFree (&binding);
    return spoken;
}

bool notifyUIAutomation (void* nativeElement, const wchar_t* text)
{
    // JUCE 8's native accessibility handle implements IRawElementProviderSimple.
    IRawElementProviderSimple* provider = nullptr;
    if (! nativeElement || FAILED (static_cast<IUnknown*> (nativeElement)->QueryInterface (IID_PPV_ARGS (&provider))))
        return false;

    BSTR message = SysAllocString (text);
    BSTR activity = SysAllocString (L"BPAlign");
    const bool sent = message && activity && SUCCEEDED (UiaRaiseNotificationEvent (
        provider, NotificationKind_ActionCompleted, NotificationProcessing_ImportantMostRecent, message, activity));
    SysFreeString (activity);
    SysFreeString (message);
    provider->Release();
    return sent;
}
}
