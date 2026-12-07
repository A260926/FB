package koanf_test

import (
	"encoding/json"
	"errors"
	"reflect"
	"testing"

	koanf "github.com/knadh/koanf/v2"
)

type memoryProvider struct {
	data  map[string]any
	bytes []byte
	err   error
}

func (p memoryProvider) Read() (map[string]any, error) { return p.data, p.err }
func (p memoryProvider) ReadBytes() ([]byte, error)    { return p.bytes, p.err }

type jsonParser struct{}

func (jsonParser) Unmarshal(b []byte) (map[string]any, error) {
	var m map[string]any
	err := json.Unmarshal(b, &m)
	return m, err
}
func (jsonParser) Marshal(m map[string]any) ([]byte, error) { return json.Marshal(m) }

func TestBaselineLoad(t *testing.T) {
	k := koanf.New(".")
	if err := k.Load(memoryProvider{data: map[string]any{"api": map[string]any{"host": "local", "port": 8080}}}, nil); err != nil {
		t.Fatal(err)
	}
	if err := k.Load(memoryProvider{bytes: []byte(`{"api":{"host":"edge"},"enabled":true}`)}, jsonParser{}); err != nil {
		t.Fatal(err)
	}
	if k.String("api.host") != "edge" || k.Int("api.port") != 8080 || !k.Bool("enabled") {
		t.Fatal(k.Raw())
	}
	if err := k.Load(memoryProvider{data: map[string]any{"api": map[string]any{"host": "edge"}}}, nil); err != nil {
		t.Fatal(err)
	}
	t.Log("BASELINE_LOAD: map and byte providers, layered overwrite, retained sibling, equal-value write")
}

func TestBaselineFailure(t *testing.T) {
	k := koanf.NewWithConf(koanf.Conf{Delim: ".", StrictMerge: true})
	if err := k.Load(memoryProvider{data: map[string]any{"port": 80}}, nil); err != nil {
		t.Fatal(err)
	}
	before := k.Raw()
	if err := k.Load(memoryProvider{data: map[string]any{"new": true, "port": "bad"}}, nil); err == nil {
		t.Fatal("strict merge should reject a different type")
	}
	if !reflect.DeepEqual(before, k.Raw()) {
		t.Fatal("failed strict merge changed values")
	}
	bad := errors.New("read failed")
	if err := k.Load(memoryProvider{err: bad}, nil); !errors.Is(err, bad) {
		t.Fatal(err)
	}
	if err := k.Load(memoryProvider{bytes: []byte("{")}, jsonParser{}); err == nil {
		t.Fatal("bad JSON accepted")
	}
	if !reflect.DeepEqual(before, k.Raw()) {
		t.Fatal("failed read changed values")
	}
	t.Log("BASELINE_FAILURE: strict, provider and parser failures preserve values")
}

func TestBaselineViews(t *testing.T) {
	k := koanf.New(".")
	if err := k.Load(memoryProvider{data: map[string]any{"api": map[string]any{"host": "local", "ports": []int{80, 443}}}}, nil); err != nil {
		t.Fatal(err)
	}
	cut, copy := k.Cut("api"), k.Copy()
	if err := k.Set("api.host", "edge"); err != nil {
		t.Fatal(err)
	}
	if cut.String("host") != "local" || copy.String("api.host") != "local" {
		t.Fatal("views alias original")
	}
	ports := cut.Get("ports").([]int)
	ports[0] = 1
	if cut.Ints("ports")[0] != 80 {
		t.Fatal("Get returned internal slice")
	}
	out := koanf.New(".")
	if err := out.MergeAt(cut, "services.front"); err != nil {
		t.Fatal(err)
	}
	if out.String("services.front.host") != "local" {
		t.Fatal(out.Raw())
	}
	out.Delete("services.front")
	if out.Exists("services") {
		t.Fatal("Delete did not prune empty ancestors")
	}
	t.Log("BASELINE_VIEWS: Cut/Copy, defensive getters, MergeAt and pruning Delete")
}

func TestBaselineCustomMerge(t *testing.T) {
	k := koanf.New(".")
	if err := k.Set("port", 80); err != nil {
		t.Fatal(err)
	}
	err := k.Load(memoryProvider{data: map[string]any{"port": 81}}, nil, koanf.WithMergeFunc(func(src, dst map[string]any) error {
		if k.Int("port") != 80 {
			return errors.New("callback read wrong value")
		}
		dst["port"] = src["port"]
		return nil
	}))
	if err != nil || k.Int("port") != 81 {
		t.Fatal(err, k.Raw())
	}
	t.Log("BASELINE_CUSTOM: untracked custom merge callback can read the instance")
}

func TestBaselineGap(t *testing.T) {
	_, explain := reflect.TypeOf(koanf.New(".")).MethodByName("Explain")
	_, tracked := reflect.TypeOf(koanf.Conf{}).FieldByName("TrackOrigins")
	if !explain && !tracked {
		t.Log("BASELINE_GAP: no Explain method and no TrackOrigins configuration; origins feature is absent")
	} else {
		t.Log("BASELINE_GAP: origins API is now present; feature tests must check its behavior")
	}
}
