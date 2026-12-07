package starter
import("encoding/json";"net/http")
func NewReader(input []byte) http.Handler {return http.HandlerFunc(func(w http.ResponseWriter,r *http.Request){if r.Method!="GET"||r.URL.Path!="/input" {http.NotFound(w,r);return};if !json.Valid(input){http.Error(w,"invalid input",400);return};w.Header().Set("Content-Type","application/json");w.Write(input)})}
