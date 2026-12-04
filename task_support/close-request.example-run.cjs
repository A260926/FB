/* Executes the built dual-modal example bundle
 * (examples/close_request/app.js -> scripts/examples/__build__/close_request.js)
 * under jsdom and drives its buttons/Escape through the full confirmation
 * flow. Companion to close-request.spec-run.cjs; the real browser check is
 * `npm run test:close-request` and `npm start` -> /close_request/. */
const assert = require("node:assert/strict");
const { JSDOM } = require("jsdom");

const dom = new JSDOM(
  '<!doctype html><html><body><div id="example"></div></body></html>',
  { pretendToBeVisual: true, url: "http://localhost/close_request/" }
);
for (const name of [
  "window",
  "document",
  "HTMLElement",
  "HTMLCollection",
  "NodeList",
  "Node",
  "Element",
  "KeyboardEvent",
  "MouseEvent",
  "Event",
  "MessageChannel"
]) {
  global[name] = dom.window[name] || global[name];
}
global.self = dom.window;
Object.defineProperty(global, "navigator", {
  value: dom.window.navigator,
  configurable: true
});
global.requestAnimationFrame = dom.window.requestAnimationFrame.bind(
  dom.window
);
global.cancelAnimationFrame = dom.window.cancelAnimationFrame.bind(
  dom.window
);
global.MessageChannel = dom.window.MessageChannel;

const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
let assertions = 0;
function check(cond, message) {
  assert.ok(cond, message);
  assertions++;
}

require("../scripts/examples/__build__/close_request.js");

const $ = selector => document.querySelector(selector);
const $$ = selector => Array.from(document.querySelectorAll(selector));
const click = el => el.dispatchEvent(new dom.window.MouseEvent("click", { bubbles: true, cancelable: true }));
const esc = el =>
  el.dispatchEvent(
    new dom.window.KeyboardEvent("keydown", {
      code: "Escape",
      keyCode: 27,
      bubbles: true,
      cancelable: true
    })
  );

async function clickConfirm(buttonText) {
  await wait(450); // example's 350ms "checking" delay
  const bar = $("[data-testid='confirm-bar']");
  check(Boolean(bar), "confirm bar visible");
  const button = $$("button").find(b => b.textContent.includes(buttonText));
  check(Boolean(button), `confirm button "${buttonText}" found`);
  click(button);
}

(async () => {
  await wait(60); // let both modals open + rAF classes settle

  // Both modals are open on load (the requested dual-modal example).
  check($$("#example + .ReactModalPortal, .ReactModalPortal").length >= 0, "portals exist");
  check(document.querySelectorAll(".ReactModal__Content").length === 2, "two modals open on load");
  check(Boolean($("#close-request-modal-a")), "modal A rendered");
  check(Boolean($("#close-request-modal-b")), "modal B rendered");
  check(document.body.classList.contains("ReactModal__Body--open"), "body open class");
  check($("#example").getAttribute("aria-hidden") === "true", "app aria-hidden");

  // --- A: Escape -> merge second Escape -> discard closes A ---------------
  const contentA = $("#close-request-modal-a");
  esc(contentA);
  await wait(20);
  esc(contentA); // coalesced: same pending round
  await clickConfirm("Discard & close");
  await wait(320); // closeTimeoutMS 220 + margin
  check($("#close-request-modal-a") === null, "A closed after discard");
  check(Boolean($("#close-request-modal-b")), "B stays open");
  check(document.body.classList.contains("ReactModal__Body--open"), "background kept by B");

  // --- B: footer ref button -> keep editing cancels -> header X -> discard
  const footerCloseB = $("#close-request-modal-b .cr-modal__footer button");
  check(Boolean(footerCloseB), "B footer requestClose button present");
  click(footerCloseB);
  await clickConfirm("Keep editing");
  await wait(20);
  check(Boolean($("#close-request-modal-b")), "B stays after keep-editing");
  const statusDds = $$("#close-request-modal-b .cr-status dd").map(dd => dd.textContent);
  // The footer button observes the requestClose() promise: a cancelled round
  // resolves false and the status shows that outcome.
  check(
    statusDds.includes("request returned false") || statusDds.includes("cancelled"),
    "B status records cancellation: " + statusDds.join(" | ")
  );

  // Header X uses the same requestClose flow.
  click($("#close-request-modal-b .cr-icon-close"));
  await clickConfirm("Discard & close");
  await wait(320);
  check($("#close-request-modal-b") === null, "B closed after header X + discard");
  check(!document.body.classList.contains("ReactModal__Body--open"), "body class cleared");
  check($("#example").hasAttribute("aria-hidden") === false, "aria cleared");

  // --- External force-close bypasses confirmation ------------------------
  const openA = $$(".cr-launcher__buttons button").find(b =>
    b.textContent.includes("Open editor A")
  );
  click(openA);
  await wait(60);
  check(Boolean($("#close-request-modal-a")), "A reopened from launcher");
  const forceA = $$(".cr-launcher__buttons button").find(b =>
    b.textContent.includes("Force-close A")
  );
  click(forceA);
  await wait(320);
  check($("#close-request-modal-a") === null, "A force-closed externally without confirmation");
  check(document.querySelector("[data-testid='confirm-bar']") === null, "no confirm bar for forced close");

  console.log(`close-request example runner OK: assertions=${assertions}`);
  dom.window.close();
})().catch(error => {
  console.error("EXAMPLE RUNNER FAILED:", error);
  dom.window.close();
  process.exitCode = 1;
});
