// Generate local, disposable TLS fixtures needed by the unchanged upstream tests.
package main

import (
 "crypto/ecdsa"
 "crypto/elliptic"
 "crypto/rand"
 "crypto/x509"
 "crypto/x509/pkix"
 "encoding/pem"
 "fmt"
 "math/big"
 "net"
 "os"
 "time"
)
func must(err error) {if err!=nil {panic(err)}}
func main() {
 key,err:=ecdsa.GenerateKey(elliptic.P256(),rand.Reader);must(err)
 now:=time.Now()
 cert:=&x509.Certificate{SerialNumber:big.NewInt(1),Subject:pkix.Name{CommonName:"localhost"},NotBefore:now.Add(-time.Hour),NotAfter:now.Add(24*time.Hour),KeyUsage:x509.KeyUsageDigitalSignature,ExtKeyUsage:[]x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth},IPAddresses:[]net.IP{net.ParseIP("127.0.0.1"),net.ParseIP("::1")},DNSNames:[]string{"localhost"}}
 der,err:=x509.CreateCertificate(rand.Reader,cert,cert,&key.PublicKey,key);must(err)
 raw,err:=x509.MarshalECPrivateKey(key);must(err)
 must(os.MkdirAll("testdata",0700))
 must(os.WriteFile("testdata/cert.pem",pem.EncodeToMemory(&pem.Block{Type:"CERTIFICATE",Bytes:der}),0600))
 must(os.WriteFile("testdata/key.pem",pem.EncodeToMemory(&pem.Block{Type:"EC PRIVATE KEY",Bytes:raw}),0600))
 fmt.Println("LOCAL_TLS_FIXTURE_READY")
}
