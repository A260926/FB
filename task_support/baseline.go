package main

import (
	"bytes"
	"fmt"
	"time"

	"github.com/golang-jwt/jwt/v5"
)

func main() {
	now := time.Unix(1700000000, 0)
	key := bytes.Repeat([]byte{1}, 32)
	claims := jwt.RegisteredClaims{Issuer: "test.example", Audience: jwt.ClaimStrings{"desk"}, ExpiresAt: jwt.NewNumericDate(now.Add(time.Hour))}
	wire, err := jwt.NewWithClaims(jwt.SigningMethodHS256, claims).SignedString(key)
	if err != nil {
		panic(err)
	}
	parser := jwt.NewParser(jwt.WithValidMethods([]string{"HS256"}), jwt.WithAudience("desk"), jwt.WithIssuer("test.example"), jwt.WithExpirationRequired(), jwt.WithTimeFunc(func() time.Time { return now }))
	calls := 0
	parsed, err := parser.ParseWithClaims(wire, &jwt.RegisteredClaims{}, func(t *jwt.Token) (any, error) { calls++; return key, nil })
	if err != nil || !parsed.Valid || calls != 1 {
		panic("validated claims")
	}
	fmt.Println("BASELINE_JWT audience=desk key-lookup=1")
}
