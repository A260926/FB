package main
import("log";"net/http";"os";"github.com/teambition/rrule-go/app")
func main(){f,e:=os.Open("fixtures/catalog.json");if e!=nil{log.Fatal(e)};defer f.Close();c,e:=app.Load(f);if e!=nil{log.Fatal(e)};log.Print("http://127.0.0.1:8080");log.Fatal(http.ListenAndServe("127.0.0.1:8080",app.Handler(c)))}
