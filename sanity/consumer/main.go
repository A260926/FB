package main
import("context";"errors";"fmt";v "github.com/go-ozzo/ozzo-validation/v4")
type Row struct{Code string `json:"code"`;Must bool};type Form struct{Rows []Row `json:"rows"`}
func main(){a:=Form{Rows:[]Row{{"",true},{"",false}}};b:=Form{Rows:[]Row{{"ok",true}}};var want interface{}=&a;n:=0
r:=v.FieldPath("Rows[*].Code",v.WithContext(func(c context.Context,value interface{})error{n++;loc,ok:=v.LocationFromContext(c);if !ok||loc.Root!=want||loc.Path[0]!="rows"||loc.Path[2]!="code"{panic("location")};row:=loc.Parent.(Row);loc.Path[0]="not-an-error-key";if row.Must&&value.(string)==""{return errors.New("required by row")};return nil}))
e:=v.ValidateStructWithContext(context.Background(),&a,r);top,ok:=e.(v.Errors);if !ok||top["rows"].(v.Errors)["0"].(v.Errors)["code"]==nil||n!=2{panic("nested errors")};want=&b;if v.ValidateStructWithContext(context.Background(),&b,r)!=nil||n!=3{panic("plan root reuse")};e=v.ValidateStructWithContext(context.Background(),&b,r,v.FieldPath("Rows[*].Unknown",v.Required));if e==nil||n!=3{panic("configuration ran callbacks")};fmt.Println("OZZO_PATH_CONSUMER_OK")}
