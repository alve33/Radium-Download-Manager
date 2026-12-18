// SPDX-License-Identifier: GPL-3.0-or-later
// Adapted from xifangczy/cat-catch (js/background.js) & Brisk Browser Extension for Radium Download Manager.
// Handles Service Worker module initialization, webRequest header & redirect correlation,
// explicit typed media detection (HLS_MANIFEST, DASH_MANIFEST, DIRECT_PROGRESSIVE, YOUTUBE_EXTRACTION, UNSUPPORTED),
// ordinary download interception with per-tab/per-URL click tracking and attachment support,
// message routing with popup/content scripts, tab badge synchronization, and Native Messaging RPC handoff.

if (typeof importScripts === "function" && typeof globalThis.G === "undefined") {
  try {
    importScripts("/js/init.js", "/js/function.js");
  } catch (_) {
    importScripts("init.js", "function.js");
  }
} else if (typeof require !== "undefined") {
  Object.assign(globalThis, require("./init.js"), require("./function.js"));
}
var G = globalThis.G;
var SourceType = globalThis.SourceType || (G && G.SourceType) || {
  HLS_MANIFEST: "HLS_MANIFEST",
  DASH_MANIFEST: "DASH_MANIFEST",
  DIRECT_PROGRESSIVE: "DIRECT_PROGRESSIVE",
  YOUTUBE_EXTRACTION: "YOUTUBE_EXTRACTION",
  UNSUPPORTED: "UNSUPPORTED"
};

let rpcRequestCounter = 1;
let sessionRestorePromise = null;
let captureSettingsPromise = null;
let captureSettingsUpdatedAt = 0;
const nativePortRecords = new Map();

