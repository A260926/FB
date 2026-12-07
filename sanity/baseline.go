package main
import("fmt";v "github.com/go-ozzo/ozzo-validation/v4")
func main(){x:=struct{Name string `json:"name"`}{""};e:=v.ValidateStruct(&x,v.Field(&x.Name,v.Required));a,ok:=e.(v.Errors);if !ok||a["name"]==nil{panic("required structured field")};x.Name="ok";if v.ValidateStruct(&x,v.Field(&x.Name,v.Required))!=nil{panic("normal value")};fmt.Println("OZZO_BASELINE_REQUIRED_AND_VALID_OK")}
