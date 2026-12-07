// This application consumes the requested API. The API implementation is not supplied.
package main
import (
 "crypto/ed25519"
 "crypto/rand"
 "fmt"
 "net"
 "sync/atomic"
 "golang.org/x/crypto/ssh"
 "golang.org/x/crypto/ssh/agent"
)
func must(err error){if err!=nil{panic(err)}}
func main(){
 var approvals atomic.Int32
 ring:=agent.NewKeyringWithOptions(agent.KeyringOptions{Confirm:func(r agent.ConfirmationRequest)error{
  if r.Comment!="build-key"||string(r.Data)!="approve local build"{panic("confirmation snapshot")}
  approvals.Add(1);return nil
 }})
 pub,priv,err:=ed25519.GenerateKey(rand.Reader);must(err);key,err:=ssh.NewPublicKey(pub);must(err)
 must(ring.Add(agent.AddedKey{PrivateKey:priv,Comment:"build-key",ConfirmBeforeUse:true}))
 a,b:=net.Pipe();done:=make(chan error,1);go func(){done<-agent.ServeAgent(ring,b);b.Close()}()
 client:=agent.NewClient(a);data:=[]byte("approve local build")
 sig,err:=client.Sign(key,data);must(err);must(key.Verify(data,sig))
 signers,err:=ring.Signers();must(err);if len(signers)!=1{panic("signer count")}
 sig,err=signers[0].Sign(rand.Reader,data);must(err);must(key.Verify(data,sig))
 must(ring.Remove(key));if _,err=signers[0].Sign(rand.Reader,data);err==nil{panic("removed signer still usable")}
 if approvals.Load()!=2{panic("confirmation count")}
 a.Close();<-done
 fmt.Println("CONFIRMATION_DEMO_OK verified=2 approvals=2 removed_handle=denied")
}
