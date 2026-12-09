// Command routing trains the classifier on a synthetic support-ticket
// stream and reports routing quality and model footprint for both the
// plain and the TF-IDF classifier.
//
//	go run ./examples/routing [-tickets 2000,8000,32000] [-seed 1]
package main

import (
	"bytes"
	"flag"
	"fmt"
	"math"
	"math/rand"
	"os"
	"runtime"
	"strconv"
	"strings"

	"github.com/jbrukh/bayesian"
)

type ticket struct {
	words []string
	queue int
}

var queues = []bayesian.Class{"billing", "login", "shipping", "refund"}

// Average ticket length and share of traffic per queue.
var (
	queueLen   = []int{120, 25, 60, 15}
	queueShare = []float64{0.15, 0.35, 0.30, 0.20}
)

const vocabSize = 3000

func genTickets(r *rand.Rand, n int) []ticket {
	out := make([]ticket, 0, n)
	for i := 0; i < n; i++ {
		u, q := r.Float64(), 0
		for acc := queueShare[0]; u > acc && q < len(queues)-1; {
			q++
			acc += queueShare[q]
		}
		l := queueLen[q]/2 + r.Intn(queueLen[q])
		ws := make([]string, l)
		for j := range ws {
			var id int
			if r.Float64() < 0.3 {
				id = q*50 + r.Intn(50)
			} else {
				id = int(math.Pow(r.Float64(), 2.5) * vocabSize)
			}
			ws[j] = "t" + strconv.Itoa(id)
		}
		out = append(out, ticket{ws, q})
	}
	return out
}

func liveHeap() uint64 {
	var m runtime.MemStats
	runtime.GC()
	runtime.GC()
	runtime.ReadMemStats(&m)
	return m.HeapAlloc
}

func evaluate(tfidf bool, train, test []ticket) {
	before := liveHeap()
	var c *bayesian.Classifier
	if tfidf {
		c = bayesian.NewClassifierTfIdf(queues...)
	} else {
		c = bayesian.NewClassifier(queues...)
	}
	for _, t := range train {
		c.Learn(t.words, queues[t.queue])
	}
	heap := liveHeap() - before
	if tfidf {
		c.ConvertTermsFreqToTfIdf()
	}
	var buf bytes.Buffer
	if err := c.WriteGob(&buf); err != nil {
		fmt.Fprintln(os.Stderr, "save:", err)
		os.Exit(1)
	}
	hits := 0
	routed := make([]int, len(queues))
	for _, t := range test {
		_, inx, _ := c.LogScores(t.words)
		routed[inx]++
		if inx == t.queue {
			hits++
		}
	}
	mode := "plain "
	if tfidf {
		mode = "tf-idf"
	}
	fmt.Printf("%s tickets=%-6d accuracy=%.3f routed=%v model=%8d B train-heap=%9d B\n",
		mode, len(train), float64(hits)/float64(len(test)), routed, buf.Len(), heap)
	runtime.KeepAlive(c)
}

func main() {
	sizes := flag.String("tickets", "2000,8000,32000", "comma separated training set sizes")
	seed := flag.Int64("seed", 1, "random seed")
	flag.Parse()

	r := rand.New(rand.NewSource(*seed))
	test := genTickets(r, 2000)
	fmt.Printf("queues=%v\n", queues)
	for _, s := range strings.Split(*sizes, ",") {
		n, err := strconv.Atoi(strings.TrimSpace(s))
		if err != nil || n <= 0 {
			fmt.Fprintln(os.Stderr, "bad -tickets value:", s)
			os.Exit(2)
		}
		train := genTickets(r, n)
		evaluate(false, train, test)
		evaluate(true, train, test)
	}
}
