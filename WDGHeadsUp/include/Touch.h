#pragma once
#include "Navigation.h"
void initializeTouch();
void pollTouch(Navigation& navigation);
// Screen sleep: millis() of the last finger contact seen by pollTouch, and a
// direct, throttled finger check usable while the panel is asleep.
uint32_t touchLastActivityMs();
bool touchFingerDown();
