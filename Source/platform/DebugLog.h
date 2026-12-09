#pragma once

namespace sinefold
{

// Message-thread diagnostics only. Never call this from the audio callback.
void debugLog (const char* format, ...);

} // namespace sinefold
