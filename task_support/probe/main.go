package main
import("bytes";"fmt";"github.com/aclements/go-obj/obj";"github.com/aclements/go-obj/task_support/fixture")
func main(){f,e:=obj.Open(bytes.NewReader(fixture.Image()));if e!=nil{panic(e)};defer f.Close();r,e:=obj.AuditELFWrites(f,obj.WriteAuditLimits{MaxTableBytes:4096,MaxWrites:128});if e!=nil{panic(e)};if len(r.Writes)!=0 || len(r.Conflicts)!=0{panic("empty dynamic table")};fmt.Println("WRITE_API_OK writes=0 conflicts=0")}
