#pragma once

/// @file embedded_ui.hpp
/// @brief The entire peep-web frontend as a constexpr string literal.
///
/// Served at GET / by the web server.  A full implementation lives here;
/// for now this is a bootstrap placeholder that will be replaced in step 6.

namespace peep::web {

inline constexpr const char* kEmbeddedUI = R"html(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0">
<title>peep-web</title>
<style>
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body { font-family: monospace; background: #1e1e1e; color: #d4d4d4; height: 100dvh; display: flex; flex-direction: column; }
  #header { padding: 12px 16px; background: #252526; border-bottom: 1px solid #3e3e42; font-size: 1rem; font-weight: bold; color: #9cdcfe; }
  #messages { flex: 1; overflow-y: auto; padding: 16px; display: flex; flex-direction: column; gap: 8px; }
  .msg { padding: 8px 12px; border-radius: 4px; max-width: 80%; white-space: pre-wrap; word-break: break-word; font-size: 0.95rem; line-height: 1.4; }
  .msg.user { background: #264f78; align-self: flex-end; }
  .msg.agent { background: #2d2d30; border-left: 3px solid #4ec9b0; }
  .msg.system { color: #888; font-style: italic; align-self: center; font-size: 0.85rem; }
  #input-row { display: flex; padding: 8px 12px; gap: 8px; background: #252526; border-top: 1px solid #3e3e42; align-items: flex-end; padding-bottom: max(8px, env(safe-area-inset-bottom)); }
  #input { flex: 1; background: #3c3c3c; border: 1px solid #555; color: #d4d4d4; padding: 10px 12px; border-radius: 4px; font-family: monospace; font-size: 1rem; resize: none; min-height: 44px; max-height: 120px; overflow-y: auto; line-height: 1.4; }
  #send-btn { background: #0e639c; color: white; border: none; padding: 0; border-radius: 4px; cursor: pointer; font-family: monospace; font-size: 1rem; min-width: 44px; min-height: 44px; width: 44px; height: 44px; flex-shrink: 0; display: flex; align-items: center; justify-content: center; }
  #send-btn:disabled { background: #555; cursor: not-allowed; }
  #status { text-align: center; padding: 4px; font-size: 0.8rem; color: #888; background: #1e1e1e; }
</style>
</head>
<body>
<div id="header">peep-web</div>
<div id="messages"></div>
<div id="status">Connecting…</div>
<div id="input-row">
  <textarea id="input" placeholder="Type a message…" disabled inputmode="text" rows="1"></textarea>
  <button id="send-btn" disabled aria-label="Send">&#9658;</button>
</div>

<script>
const messagesEl = document.getElementById('messages');
const inputEl    = document.getElementById('input');
const sendBtn    = document.getElementById('send-btn');
const statusEl   = document.getElementById('status');

let sessionId  = null;
let lastSeq    = 0;
let currentMsg = null;   // agent message element being streamed
let es         = null;   // EventSource

function appendMsg(cls, text) {
  const el = document.createElement('div');
  el.className = 'msg ' + cls;
  el.textContent = text;
  messagesEl.appendChild(el);
  messagesEl.scrollTop = messagesEl.scrollHeight;
  return el;
}

const isMobile = () => window.matchMedia('(pointer: coarse)').matches;

function setInputEnabled(enabled) {
  inputEl.disabled  = !enabled;
  sendBtn.disabled  = !enabled;
  if (enabled && !isMobile()) inputEl.focus();
}

function autoResize() {
  inputEl.style.height = 'auto';
  inputEl.style.height = Math.min(inputEl.scrollHeight, 120) + 'px';
}

async function initSession() {
  statusEl.textContent = 'Creating session…';
  const r = await fetch('/api/sessions', { method: 'POST' });
  if (!r.ok) { statusEl.textContent = 'Failed to create session'; return; }
  const data = await r.json();
  sessionId = data.id;
  statusEl.textContent = 'Session ' + sessionId.slice(0, 8) + '…';
  openStream();
  setInputEnabled(true);
}

function openStream() {
  if (es) es.close();
  es = new EventSource('/api/sessions/' + sessionId + '/stream?last_seq=' + lastSeq);

  es.addEventListener('orchestrator_deciding', () => {
    appendMsg('system', '⟳ orchestrator deciding…');
    currentMsg = null;
  });

  es.addEventListener('orchestrator_decision', e => {
    const d = JSON.parse(e.data);
    appendMsg('system', '→ ' + d.agent_name);
  });

  es.addEventListener('agent_started', e => {
    const d = JSON.parse(e.data);
    currentMsg = appendMsg('agent', '[' + d.agent_name + ']: ');
  });

  es.addEventListener('token', e => {
    const d = JSON.parse(e.data);
    if (currentMsg) currentMsg.textContent += d.token;
    messagesEl.scrollTop = messagesEl.scrollHeight;
  });

  es.addEventListener('agent_finished', () => {
    currentMsg = null;
  });

  es.addEventListener('yield_to_user', () => {
    setInputEnabled(true);
    statusEl.textContent = 'Ready';
  });

  es.addEventListener('error_event', e => {
    const d = JSON.parse(e.data);
    appendMsg('system', '✗ error: ' + d.message);
    setInputEnabled(true);
  });

  es.onerror = () => {
    statusEl.textContent = 'Stream disconnected — reconnecting…';
  };
}

async function sendMessage() {
  const text = inputEl.value.trim();
  if (!text || !sessionId) return;
  inputEl.value = '';
  autoResize();
  setInputEnabled(false);
  statusEl.textContent = 'Running…';
  appendMsg('user', text);

  const r = await fetch('/api/sessions/' + sessionId + '/messages', {
    method: 'POST',
    headers: { 'Content-Type': 'application/json' },
    body: JSON.stringify({ content: text })
  });
  if (!r.ok) {
    appendMsg('system', '✗ send failed');
    setInputEnabled(true);
  }
}

sendBtn.addEventListener('click', sendMessage);
inputEl.addEventListener('input', autoResize);
inputEl.addEventListener('keydown', e => {
  // On desktop, Enter sends; on mobile use the send button to avoid fighting the keyboard
  if (e.key === 'Enter' && !e.shiftKey && !isMobile()) { e.preventDefault(); sendMessage(); }
});

initSession();
</script>
</body>
</html>
)html";

} // namespace peep::web
