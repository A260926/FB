test:
	go test ./...
	go test ./... -short -race
	go test ./... -run=NONE -bench=. -benchmem
	env GOOS=linux GOARCH=386 go test ./...
	go vet

inspect:
	go run ./cmd/msgpack-inspect testdata/samples/*.msgpack
	go run ./cmd/msgpack-inspect -stream testdata/samples/*.msgpack
