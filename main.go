package main
import("embed";"fmt";"io/fs";"log";"net";"net/http";"os")
//go:embed web/* fixtures/project.json
var assets embed.FS
func newApp()http.Handler{m:=http.NewServeMux();m.HandleFunc("GET /api/project",func(w http.ResponseWriter,r *http.Request){b,e:=assets.ReadFile("fixtures/project.json");if e!=nil{http.Error(w,e.Error(),500);return};w.Header().Set("Content-Type","application/json");w.Write(b)});m.HandleFunc("/api/",func(w http.ResponseWriter,r *http.Request){http.Error(w,"editing is not implemented",501)});web,e:=fs.Sub(assets,"web");if e!=nil{panic(e)};m.Handle("/",http.FileServer(http.FS(web)));return m}
func main(){addr:=os.Getenv("APP_ADDR");if addr==""{addr="127.0.0.1:0"};l,e:=net.Listen("tcp",addr);if e!=nil{log.Fatal(e)};fmt.Println("APP_URL=http://"+l.Addr().String());log.Fatal(http.Serve(l,newApp()))}
