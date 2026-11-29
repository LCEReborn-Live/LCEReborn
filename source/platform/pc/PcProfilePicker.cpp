#include "platform/pc/PcProfilePicker.hpp"

#include "game/ui/UIScene_CustomMenu.hpp"
#include "platform/pc/CProfile.hpp"
#include "platform/CInput.hpp"

namespace
{
const int kTitleId = 1000;
}

PcProfilePickerPage::PcProfilePickerPage(int pad, const std::vector<PcPlayerProfile>& profiles)
    : mPad(pad), mProfiles(profiles), mResolved(false)
{
}

PcProfilePickerPage::~PcProfilePickerPage()
{
    if (!mResolved && gProfileInstance != NULL)
        gProfileInstance->ProfilePickerClosed(mPad, NULL);
}

void PcProfilePickerPage::Build(UIScene_CustomMenu& menu)
{
    menu.AddLabel(kTitleId, L"Who is playing?");
    if (mProfiles.empty()) menu.AddLabel(kTitleId + 1, L"No saved profiles. Add one in the launcher.");
    bool available = false;
    for (const auto& profile : mProfiles) available = available || PcProfileAvailable(profile);
    if (!available && !mProfiles.empty())
        menu.AddLabel(kTitleId + 1, L"No available profiles. Cancel or sign in in the launcher.");
    for (size_t index = 0; index < mProfiles.size(); ++index)
    {
        const PcPlayerProfile& profile = mProfiles[index];
        const std::wstring status = PcProfileAvailable(profile) ? L"Available"
            : (!PcProfileSessionReady(profile) ? L"Sign in required" : L"Busy");
        menu.AddButton(static_cast<int>(index), profile.name + L" - " + profile.username,
            (profile.live ? L"LCE Live - " : L"Offline - ") + status);
    }
    menu.AddButton(-1, L"Cancel", L"Return without joining.");
}

void PcProfilePickerPage::OnPress(UIScene_CustomMenu& menu, int id)
{
    if (id == -1) { OnClose(menu); menu.navigateBack(); return; }
    if (id < 0 || static_cast<size_t>(id) >= mProfiles.size() || mResolved)
        return;
    const PcPlayerProfile chosen = mProfiles[id];
    if (!PcProfileAvailable(chosen)) { menu.Rebuild(); return; }
    mResolved = true;
    const int pad = mPad;
    menu.navigateBack();
    if (gProfileInstance != NULL)
        gProfileInstance->ProfilePickerClosed(pad, &chosen);
}

bool PcProfilePickerPage::Tick(UIScene_CustomMenu& menu)
{
    if (!mResolved && !g_pInput->IsPadConnected(mPad)) {
        OnClose(menu); menu.navigateBack(); return true;
    }
    return false;
}

void PcProfilePickerPage::OnClose(UIScene_CustomMenu&)
{
    if (mResolved)
        return;
    mResolved = true;
    if (gProfileInstance != NULL)
        gProfileInstance->ProfilePickerClosed(mPad, NULL);
}

bool PcProfilePickerPage::IsOverlay() const
{
    return true;
}

bool PcProfilePickerPage::ShowLogo() const
{
    return false;
}
