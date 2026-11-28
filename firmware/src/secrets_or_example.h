#pragma once

// install.py writes include/secrets.h. Until it exists the firmware still builds,
// using the empty example, and the screen asks you to run setup.
#if __has_include("secrets.h")
#include "secrets.h"
#define HAVE_SECRETS 1
#else
#include "secrets.example.h"
#define HAVE_SECRETS 0
#endif
