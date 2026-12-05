package tview
import (
 "fmt"
 "testing"
 "github.com/gdamore/tcell/v2"
)
func TestBaselineBaseline(t *testing.T) {
 s:=tcell.NewSimulationScreen("UTF-8"); if err:=s.Init();err!=nil{t.Fatal(err)}; defer s.Fini();s.SetSize(40,12)
 left:=NewTextView().SetText("LEFT")
 field:=NewInputField().SetText("ab")
 flex:=NewFlex().AddItem(left,8,0,false).AddItem(field,0,1,true);flex.SetRect(0,0,40,6)
 app:=NewApplication().SetScreen(s).SetRoot(flex,false).SetFocus(field)
 app.ForceDraw()
 x,y,w,h:=field.GetRect();if x!=8||y!=0||w!=32||h!=6 {t.Fatalf("field rect %d,%d %dx%d",x,y,w,h)}
 lx,ly,lw,lh:=left.GetRect();if lx!=0||ly!=0||lw!=8||lh!=6{t.Fatal("left rect")}
 field.InputHandler()(tcell.NewEventKey(tcell.KeyRune,'Z',tcell.ModNone),func(p Primitive){app.SetFocus(p)})
 app.ForceDraw();if field.GetText()!="abZ"||!field.HasFocus()||app.GetFocus()!=field.textArea{t.Fatalf("normal input/focus text=%q fieldfocus=%v appfocus=%T",field.GetText(),field.HasFocus(),app.GetFocus())}
 r,_,_,_:=s.GetContent(10,0);if r!='Z'{t.Fatalf("render rune %q",r)}
 wide:=NewTextView().SetText("界");wide.SetRect(1,8,6,1);wide.Draw(s)
 r,_,_,width:=s.GetContent(1,8);if r!='界'||width!=2{t.Fatalf("wide cell %q width=%d",r,width)}
 a:=NewTextView().SetText("FIRST");b:=NewTextView().SetText("SECOND")
 grid:=NewGrid().SetRows(4,4).SetColumns(10).AddItem(a,0,0,1,1,0,0,false).AddItem(b,1,0,1,1,0,0,false).SetOffset(1,0)
 grid.SetRect(0,7,10,4);grid.Draw(s)
 gx,gy,gw,gh:=b.GetRect();if gx!=0||gy!=7||gw!=10||gh!=4{t.Fatalf("existing grid scroll rect %d,%d %dx%d",gx,gy,gw,gh)}
 fmt.Println("BASELINE grid_scroll_rows=1 visible_second_y=7")
 fmt.Printf("BASELINE layout=40x6 left=8 field=32 focus=1 text=%s wide=2\n",field.GetText())
}
