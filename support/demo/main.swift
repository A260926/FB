import AppKit
import Settings
struct PaneInput: Decodable { let id: String; let minimum: [Double]; let preferred: [Double]; let maximum: [Double] }
struct Inputs: Decodable { let panes: [PaneInput] }
final class DemoPane: NSViewController, SettingsPane {
 let input: PaneInput
 var paneIdentifier: Settings.PaneIdentifier { .init(input.id) }
 var paneTitle: String { input.id }
 init(_ input: PaneInput) { self.input=input; super.init(nibName:nil,bundle:nil) }
 required init?(coder:NSCoder) { fatalError() }
 override func loadView() {
  view=NSView(frame:NSRect(x:0,y:0,width:input.minimum[0],height:input.minimum[1]))
  let field=NSTextField(string:"Edit \(input.id) value")
  let title=NSTextField(labelWithString:"\(input.id) min \(input.minimum), preferred \(input.preferred)")
  let stack=NSStackView(views:[title,field]);stack.orientation = .vertical
  stack.translatesAutoresizingMaskIntoConstraints=false;view.addSubview(stack)
  NSLayoutConstraint.activate([view.widthAnchor.constraint(greaterThanOrEqualToConstant:input.minimum[0]),view.heightAnchor.constraint(greaterThanOrEqualToConstant:input.minimum[1]),stack.leadingAnchor.constraint(equalTo:view.leadingAnchor,constant:20),stack.topAnchor.constraint(equalTo:view.topAnchor,constant:20),stack.trailingAnchor.constraint(lessThanOrEqualTo:view.trailingAnchor,constant:-20)])
 }
}
setbuf(stdout,nil)
let app=NSApplication.shared
app.setActivationPolicy(.regular)
let input=try JSONDecoder().decode(Inputs.self,from:Data(contentsOf:URL(fileURLWithPath:"fixtures/layouts.json")))
let panes=input.panes.map(DemoPane.init)
let style:Settings.Style=CommandLine.arguments.contains("--segmented") ? .segmentedControl : .toolbarItems
let controller=SettingsWindowController(panes:panes,style:style,animated:true)
let menu=NSMenu();let root=NSMenuItem();menu.addItem(root);let appMenu=NSMenu();appMenu.addItem(withTitle:"Quit",action:#selector(NSApplication.terminate(_:)),keyEquivalent:"q");root.submenu=appMenu;app.mainMenu=menu
controller.show(pane:panes[0].paneIdentifier)
print("SETTINGS_DEMO_STARTED title=\(controller.window!.title) panes=\(panes.count) screens=\(NSScreen.screens.count)")
if CommandLine.arguments.contains("--smoke") { controller.window!.orderOut(nil) } else { app.run() }
