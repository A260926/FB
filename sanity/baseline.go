package main
import("fmt";"reflect";s "github.com/Masterminds/squirrel")
func main(){q,a,e:=s.Select("id").From("items").Where(s.Eq{"tenant":"local"}).Where("active = ?",true).PlaceholderFormat(s.Dollar).ToSql();if e!=nil||q!="SELECT id FROM items WHERE tenant = $1 AND active = $2"||!reflect.DeepEqual(a,[]interface{}{"local",true}){panic(fmt.Sprintf("%s %#v %v",q,a,e))};fmt.Println("SQUIRREL_BASELINE_SQL_ARGS_OK")}
