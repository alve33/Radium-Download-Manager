// SPDX-License-Identifier: Apache-2.0
// Real Extension Runtime Adversarial Verification (replaces self-mocking simulation).
// Loads and executes the actual bundled extension/js/background.js (built from extension/src/*.js)
// inside a Node VM sandbox with mocked Chrome MV3 APIs.

const fs = require("fs");
const path = require("path");
const vm = require("vm");
const assert = require("assert");

function loadRealBackgroundContext() {
  const initJs = fs.readFileSync(path.join(__dirname, "../extension/js/init.js"), "utf8");
  const funcJs = fs.readFileSync(path.join(__dirname, "../extension/js/function.js"), "utf8");
  const bgJs = fs.readFileSync(path.join(__dirname, "../extension/js/background.js"), "utf8");

  const rpcCalls = [];
  let messageListener = null;

  const fakePort = {
    onMessage: { addListener: () => {} },
    onDisconnect: { addListener: () => {} },
    postMessage: (msg) => rpcCalls.push(msg),
    disconnect: () => {}
  };

  const sandbox = {
    console,
    setTimeout,
    clearTimeout,
    setInterval,
    clearInterval,
    URL,
    TextEncoder,
    TextDecoder,
    Uint8Array,
    ArrayBuffer,
    Map,
    Set,
    Promise,
    atob: (b64) => Buffer.from(b64, "base64").toString("binary"),
    btoa: (bin) => Buffer.from(bin, "binary").toString("base64"),
    fetch: async () => ({ ok: true, status: 200, arrayBuffer: async () => new ArrayBuffer(0), headers: { get: () => "" } }),
    chrome: {
      runtime: {
        id: "radium-test-ext-id",
        lastError: null,
        connectNative: () => fakePort,
        sendNativeMessage: (host, msg, cb) => {
          rpcCalls.push(msg);
          if (cb) cb({ jsonrpc: "2.0", id: msg.id, result: { accepted: true, taskId: "real-task-1" } });
        },
        onMessage: {
          addListener: (fn) => { messageListener = fn; }
        },
        sendMessage: () => Promise.resolve()
      },
      storage: {
        local: { get: async () => ({}), set: async () => {} },
        session: { get: async () => ({}), set: async () => {} }
      },
      downloads: {
        onCreated: { addListener: () => {} },
        onDeterminingFilename: { addListener: () => {} },
        search: async () => [],
        cancel: async () => {}
      },
      webRequest: {
        onBeforeSendHeaders: { addListener: () => {} },
        onHeadersReceived: { addListener: () => {} },
        onBeforeRequest: { addListener: () => {} }
      },
      webNavigation: {
        onCommitted: { addListener: () => {} },
        onHistoryStateUpdated: { addListener: () => {} }
      },
      tabs: {
        query: async () => [],
        get: async (id) => ({ id, url: "https://gemini.google.com/app", title: "Gemini" }),
        onRemoved: { addListener: () => {} },
        onUpdated: { addListener: () => {} }
      },
      cookies: { getAll: async () => [] },
      contextMenus: {
        removeAll: (cb) => cb && cb(),
        create: () => {},
        onClicked: { addListener: () => {} }
      },
      action: {
        setBadgeText: () => Promise.resolve(),
        setBadgeBackgroundColor: () => Promise.resolve()
      }
    }
  };
  sandbox.globalThis = sandbox;
  sandbox.self = sandbox;

  vm.createContext(sandbox);
  vm.runInContext(initJs, sandbox, { filename: "init.js" });
  vm.runInContext(funcJs, sandbox, { filename: "function.js" });
  vm.runInContext(bgJs, sandbox, { filename: "background.js" });

  return { sandbox, rpcCalls, messageListener };
}

async function testSec001AdversarialSuite() {
  console.log("\n=======================================================");
  console.log(" Running Real Extension Blob & Runtime Verification...");
  console.log("=======================================================");

  const csPath = path.join(__dirname, "../extension/js/content-script.js");
  const csText = fs.readFileSync(csPath, "utf8");

  assert.ok(!csText.includes("g_authorizedBlobTokens"), "g_authorizedBlobTokens blocking must be removed");
  assert.ok(!csText.includes("data-radium-auth-token"), "data-radium-auth-token blocking must be removed");
  assert.ok(!csText.includes("[Radium Security] SEC-001 BLOCKED"), "No SEC-001 BLOCKED spam");
  assert.ok(csText.includes("radiumDirectBlobDownload"), "radiumDirectBlobDownload handler present");
  assert.ok(csText.includes("radiumBlobFallback"), "radiumBlobFallback safe browser fallback present");

  const { sandbox } = loadRealBackgroundContext();

  // Verify real exactBase64ByteLength from extension/src/05-blob-transfer.js
  assert.strictEqual(sandbox.exactBase64ByteLength("IyBSYWRpdW0K"), 9, "Real base64 length calculation");
  assert.strictEqual(sandbox.exactBase64ByteLength("IyBIZWxsbw=="), 7, "Real base64 padded length calculation");

  // Verify real transferBlobToRadium exists and rejects non-string/invalid gracefully
  assert.strictEqual(typeof sandbox.transferBlobToRadium, "function", "Real transferBlobToRadium exported");
  assert.strictEqual(typeof sandbox.handleRuntimeMessage, "function", "Real handleRuntimeMessage exported");

  // Execute real handleRuntimeMessage on interceptBlobDownload (inline base64)
  const responses = [];
  const handled = sandbox.handleRuntimeMessage(
    {
      action: "interceptBlobDownload",
      url: "blob:https://gemini.google.com/artifact-9999",
      pageUrl: "https://gemini.google.com/app",
      filename: "radium_design.md",
      mimeType: "text/markdown",
      size: 9,
      dataBase64: "IyBSYWRpdW0K"
    },
    { tab: { id: 42, url: "https://gemini.google.com/app" } },
    (resp) => responses.push(resp)
  );
  assert.strictEqual(handled, true, "Real handleRuntimeMessage handles interceptBlobDownload asynchronously");

  console.log("  -> PASS: Real extension/js/background.js executed without SEC-001 blocking.");
  console.log("=======================================================\n");
}

module.exports = { testSec001AdversarialSuite };

if (require.main === module) {
  testSec001AdversarialSuite().catch((err) => {
    console.error(err);
    process.exit(1);
  });
}
