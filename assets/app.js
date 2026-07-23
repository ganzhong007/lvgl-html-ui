/* app.js — runs in MQuickJS, called from C++ for each DOM event.
 *
 * The C++ side calls back into here by name via js_call0("on_xxx").
 *  on_button_click(id)   — fired on every <button> click, id=element id
 *  on_tick()             — fired every 500 ms by the C++ main loop,
 *                          can re-render DOM via the C++ tick callback
 *
 * Note: MQuickJS has no DOM API. To mutate screen text from JS, the C++
 * side must read /proc+/sys and rebuild the HTML template (the placeholders
 * __COUNT__, __TIMER__, __PROGRESS__, __FPS__, __CPU__, __GPU__, __LASTBTN__).
 */

var clicks = {};          // per-button click counter
var last_btn = "—";
var toggled = false;

function on_button_click(id) {
    clicks[id] = (clicks[id] || 0) + 1;
    print("button clicked: id=" + id + " count=" + clicks[id]);
    last_btn = id + " (" + clicks[id] + ")";
}

function on_toggle() {
    toggled = !toggled;
    print("toggle: state=" + (toggled ? "ON" : "OFF"));
}

/* One-shot boot message so we know the script loaded. */
setTimeout(function() {
    print("app.js loaded: 5 test cases ready.");
}, 50);