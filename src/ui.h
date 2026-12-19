// CT.ENGINE - user interface (Dear ImGui, custom drawn to match the approved design)
#pragma once
struct App;

void UiApplyStyle(App& a);
void UiDrawPanel(App& a);   // the phone-sized main window
void UiDrawBubble(App& a);  // the floating circle shown over games
void UiDrawMini(App& a);    // small panel of toggles that opens from the bubble
float UiMiniHeight(App& a); // logical height the mini panel wants (before scale)

// sizes in logical pixels (multiplied by App::scale)
const int kPanelW = 390;
const int kPanelH = 720;
const int kMiniW = 300;
