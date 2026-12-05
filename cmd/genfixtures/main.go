// Command genfixtures 生成固定参考值：13 人签表快照与完整纠错剧本。
// 输出写入 fixtures/generated/，内容由领域代码确定性产生，
// 供文档、页面与人工核对使用，不参与运行时逻辑。
//
// 运行：go run ./cmd/genfixtures
package main

import (
	"encoding/json"
	"log"
	"os"
	"path/filepath"

	"fencing-camp/internal/app"
	"fencing-camp/internal/bracket"
	"fencing-camp/internal/demo"
)

func main() {
	outDir := filepath.Join("fixtures", "generated")
	if err := os.MkdirAll(outDir, 0o755); err != nil {
		log.Fatal(err)
	}

	// 1. 十三人签表的初始结构参考（含镜像位置、轮空与状态）。
	b, err := bracket.New(demo.Players())
	if err != nil {
		log.Fatal(err)
	}
	writeJSON(filepath.Join(outDir, "bracket-13-reference.json"), b.View())

	// 2. 完整半决赛上游纠错剧本。
	transcript, err := demo.Run()
	if err != nil {
		log.Fatal(err)
	}
	writeJSON(filepath.Join(outDir, "demo-transcript.json"), transcript)

	// 3. 纠错前（Stage A）快照，与服务启动时的预载数据一致。
	svc := app.New()
	if err := demo.LoadStageA(svc); err != nil {
		log.Fatal(err)
	}
	stageA, err := svc.Get(demo.DemoID)
	if err != nil {
		log.Fatal(err)
	}
	writeJSON(filepath.Join(outDir, "stage-a-snapshot.json"), stageA.View())

	log.Printf("固定参考值已写入 %s", outDir)
}

func writeJSON(path string, v any) {
	raw, err := json.MarshalIndent(v, "", "  ")
	if err != nil {
		log.Fatal(err)
	}
	if err := os.WriteFile(path, raw, 0o644); err != nil {
		log.Fatal(err)
	}
}
