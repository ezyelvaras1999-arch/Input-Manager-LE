#pragma once
#include "SkseApi.h"
// Sends the Papyrus mod events of the original Input Manager:
//   "InputManager_ActionTriggered" / "InputManager_ActionReleased", strArg = action name, numArg = action id.
// A script listens with RegisterForModEvent("InputManager_ActionTriggered", "OnActionTriggered").
namespace papyrus {
void Init(const skse::Interface* skse);
void SendActionEvent(bool released, int id, const char* name);
long Sent();
}
