// CT.ENGINE - user interface (Dear ImGui, custom drawn to match the approved design)
#pragma once
struct App;

void UiApplyStyle(App& a);
void UiDrawPanel(App& a);   // the phone-sized main window
void UiDrawBubble(App& a);  // the floating circle shown over games

// sizes in logical pixels (multiplied by App::scale)
const int kPanelW = 390;
const int kPanelH = 720;
