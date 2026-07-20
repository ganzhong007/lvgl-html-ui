/* app.js — runs inside MQuickJS, called by main.cpp after fread.
 *
 *  print() is provided by MQuickJS's stdlib.
 *  setTimeout() is provided by mqjs_embed.c (fire-and-forget timer).
 *
 *  on_button_click() is invoked from C++ when the HTML <button id="mybtn">
 *  is clicked (wired via LVGLDocumentContainer::on_element_click).
 */

var click_count = 0;

function on_button_click() {
    click_count = click_count + 1;
    print('button clicked! count=' + click_count);

    /* Mutate DOM so the user sees the effect:
       find the <span id="count"> and update its text. */
    var span = document.getElementById ? document.getElementById('count') : null;
    if(span) {
        span.textContent = String(click_count);
    }
}

/* One-shot demo timer so we know the JS engine actually ticked. */
setTimeout(function() {
    print('app.js loaded; on_button_click is ready.');
}, 50);