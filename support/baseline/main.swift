import AppKit
import Settings
func check(_ value: @autoclosure () -> Bool, _ message: String) { if !value() { fatalError(message) }; print("ASSERT " + message) }
final class SamplePane: NSViewController, SettingsPane {
 let paneIdentifier: Settings.PaneIdentifier
 let paneTitle: String
 let initial: NSSize
 init(_ name: String, _ size: NSSize) { paneIdentifier = .init(name); paneTitle = name; initial = size; super.init(nibName: nil, bundle: nil) }
 required init?(coder: NSCoder) { fatalError() }
 override func loadView() {
  view = NSView(frame: NSRect(origin: .zero, size: initial))
  let label = NSTextField(labelWithString: paneTitle)
  label.translatesAutoresizingMaskIntoConstraints = false
  view.addSubview(label)
  NSLayoutConstraint.activate([view.widthAnchor.constraint(greaterThanOrEqualToConstant: initial.width), view.heightAnchor.constraint(greaterThanOrEqualToConstant: initial.height), label.leadingAnchor.constraint(equalTo: view.leadingAnchor, constant: 12), label.topAnchor.constraint(equalTo: view.topAnchor, constant: 12)])
 }
}
setbuf(stdout, nil)
let app = NSApplication.shared
app.setActivationPolicy(.accessory)
func drain() { RunLoop.current.run(until: Date(timeIntervalSinceNow: 0.08)) }
for style in [Settings.Style.toolbarItems, .segmentedControl] {
 let a = SamplePane("General", NSSize(width: 420, height: 240))
 let b = SamplePane("Advanced", NSSize(width: 620, height: 380))
 let controller = SettingsWindowController(panes: [a, b], style: style, animated: false)
 controller.show(pane: a.paneIdentifier); drain()
 let w = controller.window!
 w.contentView!.layoutSubtreeIfNeeded()
 check(w.title == "General", "active pane title")
 check(a.view.window === w && a.view.superview != nil, "real pane attached to NSWindow")
 check(!a.view.translatesAutoresizingMaskIntoConstraints, "production edge constraints active")
 check(abs(a.view.frame.width - w.contentView!.bounds.width) < 2, "pane spans window content width")
 let count = w.toolbar!.items.count
 controller.show(pane: b.paneIdentifier); drain(); w.contentView!.layoutSubtreeIfNeeded()
 check(w.title == "Advanced" && b.view.window === w, "production tab switch attaches destination")
 check(w.toolbar!.items.count == count, "toolbar survives tab switch")
 let content = w.contentRect(forFrameRect: w.frame)
 let roundtrip = w.frameRect(forContentRect: content)
 check(abs(roundtrip.height - w.frame.height) < 0.01, "AppKit content frame conversion")
 print("OBS native-window-visible=\(w.isVisible) screens=\(NSScreen.screens.count) assignedScreen=\(w.screen != nil)")
 print("OBS style=\(style) content=\(content.size) frame=\(w.frame.size) scale=\(w.backingScaleFactor)")
 w.orderOut(nil)
}
print("SETTINGS_BASELINE_NATIVE_TABS_CONSTRAINTS_PASS")
