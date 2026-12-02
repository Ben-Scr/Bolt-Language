#pragma once

// Private argc convention between the static AOT wmain and br_process_arguments.
// The original -1 convention always uses CommandLineToArgvW.
inline constexpr int bolt_wide_crt_argc = -2;
