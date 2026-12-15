// SPDX-License-Identifier: Apache-2.0
// Radium Download Manager — Isolated TeraBox Share Resolver
#pragma once

#include "terabox/terabox_api.h"
#include "terabox/terabox_types.h"

#include <atomic>
#include <string>
#include <vector>

namespace radium::terabox {

class TeraBoxShareResolver {
public:
    static TeraBoxResult<TeraBoxProbeInfo> ResolveShare(
        TeraBoxApiClient& api,
        const TeraBoxParsedUrl& parsed,
        const TeraBoxTransferOptions& options,
        const std::atomic<bool>& cancel_flag);
};

} // namespace radium::terabox
