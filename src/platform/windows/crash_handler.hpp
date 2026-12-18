// SPDX-License-Identifier: Apache-2.0
#pragma once

namespace radium::platform {

// Installs Windows-native structured exception, vectored exception, invalid-parameter,
// and purecall handlers that write MiniDump (.dmp) + sanitized crash metadata JSON to
// %LOCALAPPDATA%\Radium\crashes\ (retaining the last 5 dumps).
void InstallWindowsCrashHandler();

} // namespace radium::platform
