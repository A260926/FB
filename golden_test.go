package rardecode

import (
	"bytes"
	"crypto/sha256"
	"encoding/hex"
	"io"
	"os"
	"path/filepath"
	"sort"
	"strconv"
	"testing"
)

// goldenOutputs maps "archive|file-index" to the SHA-256 of the decoded
// file contents as produced by the original implementation. The small
// sample archives include solid archives whose later files reference the
// early contents of earlier files; any change to the window/copy logic must
// keep these byte-identical.
var goldenOutputs = map[string]string{
	"legal-0101.rar|0": "198f1455b9d6cc3ab381080fdddb1284f1fb2bf89272c6d919770c76c3c8e0bc",
	"legal-0102.rar|0": "14f56c0b4bd38c5f0811dcd9513cd9ffe1641624bd420270bef1731c7036cae0",
	"legal-0102.rar|1": "b2624c4a880fd5ddeccd0259fc621387537a332546cc2869944dabca1d563a43",
	"legal-0102.rar|2": "33ce317ed0356f5670dba6025660bcaeaa35b2968ad121de7d70ab0363140664",
	"legal-0102.rar|3": "8fc6d2c33a62c3c5433e968f598b75bb266d6ad5dd0f092c706905416d773a9b",
	"legal-0102.rar|4": "ad3ca1c235d7160551f1f212025bf1ac67728a087dd43b18fa075d16754d8980",
	"legal-0103.rar|0": "694dbb5a2ca41f7f708ce6b2cd1a066381cc482d55f3ecf5c0d88c4bb220b69f",
	"legal-0103.rar|1": "8420669bb87922eb57b8c587db63d9af66cc027b22716d0888fa02925307b3d9",
	"legal-0103.rar|2": "9a5930ed51bb7374c6ea7292447c686a39d60a9c47560e2eedf1e544e2de3cb7",
	"legal-0103.rar|3": "6bee0f49faf7197bf28d3b1ad1a45d9a979c4b1d7eaad5288798aca789531375",
	"legal-0103.rar|4": "114728e7a34eda63fdaceaf34d3637573270b54e2e3d1a3c7e9e588fdefc76c1",
	"legal-0104.rar|0": "62398f6833363efe8ae2604c3810afeefec8f01ac855f9aabf6c341ee60527c9",
	"legal-0104.rar|1": "9e6395fadf7ac8f5c60fbe36b343a3ef09b06e8458c4514abe58e8267ad792f2",
	"legal-0105.rar|0": "b53e27794db8f077ae9f5eb4035ea2b57585864ce04fe3c08feb32174b91025e",
	"legal-0105.rar|1": "2653fea05d8d7267f5a8d09b5824a5e0f33c2dc00fe9198e2993dd0a29e25da7",
	"legal-0105.rar|2": "6d1fdb29e11c6cce2c2b38c00a485078be2cb691d07c62b5b84cdbc0043e5e6a",
	"legal-0105.rar|3": "ec14b8b82460482eda84dce0881a941ca835093481991ca8b930899b57bf1158",
	"legal-0105.rar|4": "90c3b432b6c08290aaffcfe9b7653b6f793571919474b7f58609e23f3f5a97d6",
	"legal-0106.rar|0": "7e45af8a8a8980575dfefc27908256aadf5f7da056dfc1c671eb6489a7b58d8f",
	"legal-0106.rar|1": "7b06e369a3a49f2ba0a6d7d5bdad6fd94323df2ed858d8fb8c2be6e150572813",
}

// decodeGoldenWhole decodes archive name and returns the per-file outputs
// using io.Copy (the WriteTo fast path).
func decodeGoldenWhole(t *testing.T, data []byte) [][]byte {
	t.Helper()
	r, err := NewReader(bytes.NewReader(data))
	if err != nil {
		t.Fatalf("NewReader: %v", err)
	}
	var outs [][]byte
	for {
		_, err := r.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			t.Fatalf("Next: %v", err)
		}
		var buf bytes.Buffer
		if _, err := io.Copy(&buf, r); err != nil {
			t.Fatalf("Copy: %v", err)
		}
		outs = append(outs, buf.Bytes())
	}
	return outs
}

// decodeGoldenBytes decodes archive name using one ReadByte at a time.
func decodeGoldenBytes(t *testing.T, data []byte) [][]byte {
	t.Helper()
	r, err := NewReader(bytes.NewReader(data))
	if err != nil {
		t.Fatalf("NewReader: %v", err)
	}
	var outs [][]byte
	for {
		_, err := r.Next()
		if err == io.EOF {
			break
		}
		if err != nil {
			t.Fatalf("Next: %v", err)
		}
		var buf bytes.Buffer
		for {
			c, err := r.ReadByte()
			if err == io.EOF {
				break
			}
			if err != nil {
				t.Fatalf("ReadByte: %v", err)
			}
			buf.WriteByte(c)
		}
		outs = append(outs, buf.Bytes())
	}
	return outs
}

func TestGoldenTestdataOutputs(t *testing.T) {
	files, _ := filepath.Glob(filepath.Join("testdata", "*.rar"))
	sort.Strings(files)
	if len(files) == 0 {
		t.Skip("no sample archives")
	}
	for _, name := range files {
		data, err := os.ReadFile(name)
		if err != nil {
			t.Fatal(err)
		}
		base := filepath.Base(name)
		whole := decodeGoldenWhole(t, data)
		bytewise := decodeGoldenBytes(t, data)
		if len(whole) != len(bytewise) {
			t.Fatalf("%s: whole has %d files, byte path %d", base, len(whole), len(bytewise))
		}
		for i, got := range whole {
			key := base + "|" + strconv.Itoa(i)
			sum := sha256.Sum256(got)
			gotHash := hex.EncodeToString(sum[:])
			want, ok := goldenOutputs[key]
			if !ok {
				t.Errorf("%s: no golden hash for file %d (%d bytes)", base, i, len(got))
				continue
			}
			if gotHash != want {
				t.Errorf("%s file %d (%d bytes): whole-path hash mismatch\n got %s\nwant %s", base, i, len(got), gotHash, want)
			}
			if !bytes.Equal(got, bytewise[i]) {
				t.Errorf("%s file %d: byte-at-a-time output differs from whole-read output (whole=%d byte=%d)", base, i, len(got), len(bytewise[i]))
			}
		}
	}
}
