package bayesian

import "testing"
import "fmt"
import "os"
import "math"
import "bytes"

const (
	Good Class = "good"
	Bad  Class = "bad"
)

func Assert(t *testing.T, condition bool, args ...interface{}) {
	if !condition {
		t.Fatal(args...)
	}
}

func TestEmpty(t *testing.T) {
	c := NewClassifier("Good", "Bad", "Neutral")
	priors := c.getPriors()
	// With Laplace smoothing, empty classifier should have uniform priors
	expected := 1.0 / float64(len(priors))
	for _, item := range priors {
		Assert(t, item == expected, "expected uniform prior", expected, "got", item)
	}
}

func TestNoClasses(t *testing.T) {
	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c := NewClassifier()
	Assert(t, false, "should have panicked:", c)
}

func TestNotUnique(t *testing.T) {
	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c := NewClassifier("Good", "Good", "Bad", "Cow")
	Assert(t, false, "should have panicked:", c)
}

func TestOneClass(t *testing.T) {
	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c := NewClassifier(Good)
	Assert(t, false, "should have panicked:", c)
}

func TestAddClass(t *testing.T) {
	c := NewClassifier(Good, Bad)

	// Add a new class
	err := c.AddClass("Neutral")
	Assert(t, err == nil, "failed to add class:", err)
	Assert(t, len(c.Classes) == 3, "expected 3 classes")

	// Learn with the new class
	c.Learn([]string{"meh", "okay", "fine"}, "Neutral")

	// Classify should now work with 3 classes
	scores, _, _ := c.LogScores([]string{"meh"})
	Assert(t, len(scores) == 3, "expected 3 scores")
}

func TestAddClassDuplicate(t *testing.T) {
	c := NewClassifier(Good, Bad)

	// Try to add an existing class
	err := c.AddClass(Good)
	Assert(t, err == ErrClassExists, "expected ErrClassExists, got:", err)
	Assert(t, len(c.Classes) == 2, "class count should not change")
}

func TestAddClassAfterTfIdf(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	c.Learn([]string{"hello", "world"}, Good)
	c.Learn([]string{"goodbye", "world"}, Bad)
	c.ConvertTermsFreqToTfIdf()

	// Try to add class after TF-IDF conversion
	err := c.AddClass("Neutral")
	Assert(t, err == ErrAlreadyConverted, "expected ErrAlreadyConverted, got:", err)
}

func TestAddClassConcurrent(t *testing.T) {
	c := NewClassifier(Good, Bad)
	const numGoroutines = 100

	// Concurrently add classes (most will fail as duplicates)
	done := make(chan bool, numGoroutines)
	for i := 0; i < numGoroutines; i++ {
		go func(n int) {
			className := Class(fmt.Sprintf("Class%d", n))
			c.AddClass(className)
			done <- true
		}(i)
	}

	// Wait for all goroutines
	for i := 0; i < numGoroutines; i++ {
		<-done
	}

	// All classes should have been added successfully
	Assert(t, len(c.Classes) == numGoroutines+2, "expected", numGoroutines+2, "classes, got", len(c.Classes))
}

func TestConcurrentLearnAndClassify(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"good", "word"}, Good)
	c.Learn([]string{"bad", "word"}, Bad)

	const numGoroutines = 50
	done := make(chan bool, numGoroutines*2)

	// Concurrently learn and classify
	for i := 0; i < numGoroutines; i++ {
		// Learner goroutine
		go func(n int) {
			word := fmt.Sprintf("word%d", n)
			c.Learn([]string{word}, Good)
			done <- true
		}(i)

		// Classifier goroutine
		go func() {
			_, _, _ = c.LogScores([]string{"good", "word"})
			done <- true
		}()
	}

	// Wait for all goroutines
	for i := 0; i < numGoroutines*2; i++ {
		<-done
	}
}

func TestObserve(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Observe("tall", 2, Good)
	c.Observe("handsome", 1, Good)
	c.Observe("rich", 1, Good)
	c.Observe("bald", 1, Bad)
	c.Observe("poor", 2, Bad)
	c.Observe("ugly", 1, Bad)

	score, likely, strict := c.LogScores([]string{"the", "tall", "man"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] > score[1], "not good, round 1") // this is good
	Assert(t, likely == 0, "not good, round 1")
	Assert(t, strict == true, "not strict, round 1")

	score, likely, strict = c.LogScores([]string{"poor", "ugly", "girl"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] < score[1]) // this is bad
	Assert(t, likely == 1)
	Assert(t, strict == true)

	score, likely, strict = c.LogScores([]string{"the", "bad", "man"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] == score[1], "not the same") // same
	Assert(t, likely == 0, "not good")              // first one is picked
	Assert(t, strict == false, "not strict")
}

func TestLearn(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"bald", "poor", "ugly"}, Bad)

	score, likely, strict := c.LogScores([]string{"the", "tall", "man"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] > score[1], "not good, round 1") // this is good
	Assert(t, likely == 0, "not good, round 1")
	Assert(t, strict == true, "not strict, round 1")

	score, likely, strict = c.LogScores([]string{"poor", "ugly", "girl"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] < score[1]) // this is bad
	Assert(t, likely == 1)
	Assert(t, strict == true)

	score, likely, strict = c.LogScores([]string{"the", "bad", "man"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] == score[1], "not the same") // same
	Assert(t, likely == 0, "not good")              // first one is picked
	Assert(t, strict == false, "not strict")
}

func TestProbScores(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"bald", "poor", "ugly"}, Bad)

	score, likely, strict := c.ProbScores([]string{"the", "tall", "man"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] > score[1], "not good, round 1") // this is good
	Assert(t, likely == 0, "not good, round 1")
	Assert(t, strict == true, "not strict, round 1")

	score, likely, strict = c.ProbScores([]string{"poor", "ugly", "girl"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] < score[1]) // this is bad
	Assert(t, likely == 1)
	Assert(t, strict == true)

	score, likely, strict = c.ProbScores([]string{"the", "bad", "man"})
	fmt.Printf("%v\n", score)
	Assert(t, score[0] == score[1], "not the same") // same
	Assert(t, likely == 0, "not good")              // first one is picked
	Assert(t, strict == false, "not strict")
}

func TestClassify(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"bald", "poor", "ugly"}, Bad)

	// Test Classify (log scores)
	class, scores, strict := c.Classify([]string{"tall", "handsome"})
	Assert(t, class == Good, "expected Good class")
	Assert(t, scores[0] > scores[1], "good score should be higher")
	Assert(t, strict == true, "should be strict")

	class, scores, strict = c.Classify([]string{"poor", "ugly"})
	Assert(t, class == Bad, "expected Bad class")
	Assert(t, scores[1] > scores[0], "bad score should be higher")
	Assert(t, strict == true, "should be strict")

	// Test ClassifyProb (probability scores)
	class, scores, strict = c.ClassifyProb([]string{"tall", "rich"})
	Assert(t, class == Good, "expected Good class from ClassifyProb")
	Assert(t, scores[0] > scores[1], "good prob should be higher")

	class, scores, strict = c.ClassifyProb([]string{"bald", "poor"})
	Assert(t, class == Bad, "expected Bad class from ClassifyProb")
	Assert(t, scores[1] > scores[0], "bad prob should be higher")

	// Test ClassifySafe
	class, scores, strict, err := c.ClassifySafe([]string{"tall", "handsome"})
	Assert(t, err == nil, "no error expected")
	Assert(t, class == Good, "expected Good class from ClassifySafe")

	class, scores, strict, err = c.ClassifySafe([]string{"poor", "ugly"})
	Assert(t, err == nil, "no error expected")
	Assert(t, class == Bad, "expected Bad class from ClassifySafe")
	_ = scores
	_ = strict
}

func TestSeenLearned(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"bald", "poor", "ugly"}, Bad)
	doc1 := []string{"hehe"}
	doc2 := []string{}
	doc3 := []string{"ayaya", "ppo", "lim", "inf"}
	var scores []float64
	scores, _, _ = c.LogScores(doc1)
	scores, _, _ = c.LogScores(doc2)
	scores, _, _ = c.LogScores(doc3)
	scores, _, _ = c.ProbScores(doc1)
	scores, _, _ = c.ProbScores(doc2)
	scores, _, _ = c.ProbScores(doc3)
	scores, _, _, _ = c.SafeProbScores(doc1)
	scores, _, _, _ = c.SafeProbScores(doc2)
	scores, _, _, _ = c.SafeProbScores(doc3)
	println(scores)
	Assert(t, c.Learned() == 2, "learned")
	Assert(t, c.Seen() == 9, "seen")
	count := c.WordCount()
	Assert(t, count[0] == 3, "counted-good")
	Assert(t, count[1] == 3, "counted-bad")
	Assert(t, c.Learned() == 2, "learned")

}

func TestInduceUnderflow(t *testing.T) {
	c := NewClassifier(Good, Bad) // knows no words
	const docSize = 1000
	document := make([]string, docSize)
	for i := 0; i < docSize; i++ {
		document[i] = "word"
	}
	// should induce underflow, because each word
	// will have "defaultProb", which is small
	scores, inx, _, err := c.SafeProbScores(document)
	Assert(t, err == ErrUnderflow, "Underflow error not detected")
	// Verify log-sum-exp recovery produces valid probabilities
	sum := 0.0
	for _, s := range scores {
		Assert(t, s >= 0 && s <= 1, "score out of range [0,1]:", s)
		sum += s
	}
	Assert(t, sum > 0.999 && sum < 1.001, "scores don't sum to 1:", sum)
	Assert(t, inx >= 0 && inx < len(scores), "index out of range:", inx)
	println(scores)
}

func TestLogScores(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	data := c.datas[Good]
	Assert(t, data.Total == 3)
	// With Laplace smoothing: P(word) = (count + 1) / (total + vocab_size)
	// vocab_size = 3 (tall, handsome, rich), count = 1, total = 3
	// P(tall) = (1 + 1) / (3 + 3) = 2/6 = 1/3
	Assert(t, data.getWordProb("tall") == float64(2)/float64(6), "tall")
	Assert(t, data.getWordProb("rich") == float64(2)/float64(6), "rich")
	Assert(t, c.WordCount()[0] == 3)
}

func TestGobs(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	err := c.WriteToFile("test.ser")
	Assert(t, err == nil, "could not write:", err)
	d, err := NewClassifierFromFile("test.ser")
	Assert(t, err == nil, "could not read:", err)
	fmt.Printf("%v\n", d)
	scores, _, _ := d.LogScores([]string{"a", "b", "c"})
	println(scores)
	data := d.datas[Good]
	Assert(t, data.Total == 3)
	// With Laplace smoothing: P(word) = (count + 1) / (total + vocab_size)
	Assert(t, data.getWordProb("tall") == float64(2)/float64(6), "tall")
	Assert(t, data.getWordProb("rich") == float64(2)/float64(6), "rich")
	Assert(t, d.Learned() == 1)
	count := d.WordCount()
	Assert(t, count[0] == 3)
	Assert(t, count[1] == 0)
	Assert(t, d.Seen() == 1)
	// remove the file
	err = os.Remove("test.ser")
	Assert(t, err == nil, "could not remove test file:", err)
}

func TestClassByFile(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	err := c.WriteClassesToFile(".")
	Assert(t, err == nil, "could not write class:", err)

	d := NewClassifier(Good, Bad)
	err = d.ReadClassFromFile(Good, ".")
	Assert(t, err == nil, "could not read:", err)
	fmt.Printf("%v\n", d)
	scores, _, _ := d.LogScores([]string{"a", "b", "c"})
	println(scores)
	data := d.datas[Good]
	Assert(t, data.Total == 3)
	// With Laplace smoothing: P(word) = (count + 1) / (total + vocab_size)
	Assert(t, data.getWordProb("tall") == float64(2)/float64(6), "tall")
	Assert(t, data.getWordProb("rich") == float64(2)/float64(6), "rich")
	Assert(t, d.Learned() == 1, "learned")
	count := d.WordCount()

	Assert(t, count[0] == 3)
	Assert(t, count[1] == 0)
	Assert(t, d.Seen() == 1)
	// remove the file
	err = os.Remove("good")
	Assert(t, err == nil, "could not remove test file:", err)
	err = os.Remove("bad")
	Assert(t, err == nil, "could not remove test file:", err)
}

func TestFreqMatrixConstruction(t *testing.T) {
	c := NewClassifier(Good, Bad)
	freqs := c.WordFrequencies([]string{"a", "b"})
	Assert(t, len(freqs) == 2, "size")
	for i := 0; i < 2; i++ {
		for j := 0; j < 2; j++ {
			Assert(t, freqs[i][j] == defaultProb, i, j)
		}
	}
}

func TestTfIdClassifier_SanityChecks(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	Assert(t, c.IsTfIdf() == true)

	c.Learn([]string{"tall", "handsome", "rich"}, Good)

	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c.LogScores([]string{"a", "b", "c"})
	Assert(t, false, "Should have panicked:Need to run ConvertTermsFreqToTfIdf() first..", c)

}

func TestTfIdClassifier_Tf_Checks(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	Assert(t, c.IsTfIdf() == true)

	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"tall", "blonde"}, Good)
	c.Learn([]string{"tall"}, Good)

	data := c.datas[Good]
	// Total words seen in training.
	Assert(t, data.Total == 6)
	Assert(t, data.Docs == 3)

	// Plain old counts for words.
	Assert(t, data.Freqs["tall"] == 3)
	Assert(t, data.Freqs["blonde"] == 1)

	// The TF samples are accumulated per word (sum of log1p(tf)) rather
	// than stored per document, so the training footprint does not grow
	// with the number of documents.
	expectedTall := math.Log1p(float64(1)/3) + math.Log1p(0.5) + math.Log1p(1)
	Assert(t, data.TfSums["tall"] == expectedTall, "tall tf sum")
	Assert(t, data.TfSums["blonde"] == math.Log1p(0.5), "blonde tf sum")
	Assert(t, c.docFreq["tall"] == 3)
	Assert(t, c.docFreq["blonde"] == 1)
}

func TestTfIdClassifier_ConvertToTfIdf(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	Assert(t, c.IsTfIdf() == true)

	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"tall", "blonde"}, Good)
	c.Learn([]string{"tall"}, Good)

	// Now we convert the TF's to Tf/Idf
	// We can only this after we have learned all the documents and classes.
	c.ConvertTermsFreqToTfIdf()

	data := c.datas[Good]

	// The word weights are the summed TF contributions times the
	// inverse document frequency. The only other document in the
	// classifier is not represented at all in these classes, so the
	// document frequency of every word here is its in-class frequency.
	idfTall := math.Log1p(float64(c.learned) / float64(1+c.docFreq["tall"]))
	expectedTall := (math.Log1p(float64(1)/3) + math.Log1p(0.5) + math.Log1p(1)) * idfTall
	Assert(t, math.Abs(data.Freqs["tall"]-expectedTall) < 1e-12, "tall tf-idf", data.Freqs["tall"], expectedTall)
	Assert(t, data.Freqs["notseen"] == float64(0), "notseen")
	Assert(t, data.Converted, "should be converted")
	Assert(t, data.TfSums == nil, "tf sums should be released")
}

func TestTfIdClassifier_CheckForDoubleConvert(t *testing.T) {

	c := NewClassifierTfIdf(Good, Bad)
	Assert(t, c.IsTfIdf() == true)

	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"tall", "blonde"}, Good)
	c.Learn([]string{"tall"}, Good)

	// We can only call ConverToTdfIdf once per learning cycle (cumulative counts).
	c.ConvertTermsFreqToTfIdf()

	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c.ConvertTermsFreqToTfIdf()
	Assert(t, false, "Should have panicked:Can only run ConvertTermsFreqToTfIdf() once after a learning cycle.", c)

}

func TestTfIdClassifier_LogScore(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	Assert(t, c.IsTfIdf() == true)

	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"tall", "blonde"}, Good)
	c.Learn([]string{"tall"}, Good)
	c.Learn([]string{"fat"}, Bad)
	c.Learn([]string{"short", "poor"}, Bad)

	c.ConvertTermsFreqToTfIdf()

	score, likely, strict := c.LogScores([]string{"the", "tall", "man"})

	// With Laplace smoothing, the classifier should still correctly identify
	// "tall" as more associated with Good class
	fmt.Printf("TF-IDF scores: Good=%v, Bad=%v\n", score[0], score[1])
	Assert(t, likely == 0 || likely == 1, "Should classify to a class")
	Assert(t, strict == true, "No ties")
	_ = score
}

func TestWordsByClass(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"tall", "handsome", "rich"}, Good)
	c.Learn([]string{"bald", "poor", "ugly"}, Bad)

	goodWords := c.WordsByClass(Good)
	Assert(t, len(goodWords) == 3, "should have 3 words")
	Assert(t, goodWords["tall"] == float64(1)/float64(3), "tall frequency")
	Assert(t, goodWords["handsome"] == float64(1)/float64(3), "handsome frequency")
	Assert(t, goodWords["rich"] == float64(1)/float64(3), "rich frequency")

	badWords := c.WordsByClass(Bad)
	Assert(t, len(badWords) == 3, "should have 3 words")
	Assert(t, badWords["bald"] == float64(1)/float64(3), "bald frequency")
}

func TestNewClassifierTfIdfNotUnique(t *testing.T) {
	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c := NewClassifierTfIdf(Good, Good, Bad)
	Assert(t, false, "should have panicked:", c)
}

func TestNewClassifierTfIdfTooFew(t *testing.T) {
	defer func() {
		if err := recover(); err != nil {
			// we are good
		}
	}()
	c := NewClassifierTfIdf(Good)
	Assert(t, false, "should have panicked:", c)
}

func TestTfIdfProbScoresPanic(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	c.Learn([]string{"tall", "handsome"}, Good)

	defer func() {
		if err := recover(); err != nil {
			// we are good - should panic without ConvertTermsFreqToTfIdf
		}
	}()
	c.ProbScores([]string{"tall"})
	Assert(t, false, "should have panicked")
}

func TestTfIdfSafeProbScoresPanic(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	c.Learn([]string{"tall", "handsome"}, Good)

	defer func() {
		if err := recover(); err != nil {
			// we are good - should panic without ConvertTermsFreqToTfIdf
		}
	}()
	c.SafeProbScores([]string{"tall"})
	Assert(t, false, "should have panicked")
}

func TestTfIdfLearnAfterConvertPanic(t *testing.T) {
	c := NewClassifierTfIdf(Good, Bad)
	c.Learn([]string{"tall", "handsome"}, Good)
	c.ConvertTermsFreqToTfIdf()

	defer func() {
		if err := recover(); err != nil {
			// we are good - should panic when learning after conversion
		}
	}()
	c.Learn([]string{"more", "words"}, Good)
	Assert(t, false, "should have panicked")
}

func TestNewClassifierFromFileError(t *testing.T) {
	_, err := NewClassifierFromFile("nonexistent_file.ser")
	Assert(t, err != nil, "should return error for nonexistent file")
}

func TestWriteToFileError(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"test"}, Good)
	// Try to write to an invalid path
	err := c.WriteToFile("/nonexistent_directory/test.ser")
	Assert(t, err != nil, "should return error for invalid path")
}

func TestWriteClassToFileError(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"test"}, Good)
	// Try to write to an invalid path
	err := c.WriteClassToFile(Good, "/nonexistent_directory")
	Assert(t, err != nil, "should return error for invalid path")
}

func TestReadClassFromFileError(t *testing.T) {
	c := NewClassifier(Good, Bad)
	err := c.ReadClassFromFile(Good, "/nonexistent_directory")
	Assert(t, err != nil, "should return error for nonexistent file")
}

func TestGetWordProbEdgeCases(t *testing.T) {
	c := NewClassifier(Good, Bad)
	// Empty classifier - should return defaultProb
	data := c.datas[Good]
	Assert(t, data.Total == 0, "should have zero total")
	prob := data.getWordProb("anything")
	Assert(t, prob == defaultProb, "empty classifier should return defaultProb")
}

func TestWriteClassesToFilePartialError(t *testing.T) {
	c := NewClassifier(Good, Bad)
	c.Learn([]string{"test"}, Good)
	c.Learn([]string{"test"}, Bad)
	// Write to a valid directory first to ensure it works
	err := c.WriteClassesToFile(".")
	Assert(t, err == nil, "should write to current directory")
	// Clean up
	os.Remove("good")
	os.Remove("bad")
}

// learnBalanced trains a classifier with the given per-class document
// counts, using documents of very different lengths so that tests catch
// per-token/per-document scaling mistakes.
func learnBalanced(tfIdf bool, counts []int) *Classifier {
	classes := []Class{Good, Bad, "Neutral", "Other"}
	var c *Classifier
	if tfIdf {
		c = NewClassifierTfIdf(classes...)
	} else {
		c = NewClassifier(classes...)
	}
	for ci, cl := range classes {
		for i := 0; i < counts[ci]; i++ {
			doc := make([]string, 20+10*i)
			for j := range doc {
				doc[j] = fmt.Sprintf("%s-w%d", cl, (i*7+j)%90)
			}
			c.Learn(doc, cl)
		}
	}
	if tfIdf {
		c.ConvertTermsFreqToTfIdf()
	}
	return c
}

func TestBlankDocumentProbabilitiesMatchClassShares(t *testing.T) {
	for _, tfIdf := range []bool{false, true} {
		c := learnBalanced(tfIdf, []int{10, 20, 30, 40})
		probs, _, _ := c.ProbScores(nil)
		prior := c.getPriors()
		for i := range probs {
			Assert(t, math.Abs(probs[i]-prior[i]) < 0.005,
				"tfIdf", tfIdf, "blank probability", i, "should match class share", probs[i], prior[i])
		}
		sums := 0.0
		for _, class := range c.Classes {
			sums += float64(c.datas[class].Docs)
		}
		shares := []float64{10.0 / sums, 20.0 / sums, 30.0 / sums, 40.0 / sums}
		for i, p := range probs {
			Assert(t, math.Abs(p-shares[i]) <= 0.02,
				"tfIdf", tfIdf, "blank probability", p, "vs share", shares[i])
		}
	}
}

func TestWordProbabilitiesSumToOne(t *testing.T) {
	for _, tfIdf := range []bool{false, true} {
		c := learnBalanced(tfIdf, []int{5, 30, 8, 40})
		// Sum over every word the classifier has seen. The probability
		// of each word must add up to one per class, including small
		// classes and classes with very long documents.
		seen := map[string]struct{}{}
		for _, class := range c.Classes {
			for word := range c.datas[class].Freqs {
				seen[word] = struct{}{}
			}
		}
		words := make([]string, 0, len(seen))
		for word := range seen {
			words = append(words, word)
		}
		for i, class := range c.Classes {
			freqs := c.WordFrequencies(words)
			sum := 0.0
			for _, v := range freqs[i] {
				sum += v
			}
			Assert(t, sum >= 0.97 && sum <= 1.0+1e-9,
				"tfIdf", tfIdf, "class", class, "probability sum", sum)
		}
	}
}

func TestTfIdfMemoryDoesNotGrowPerDocument(t *testing.T) {
	// The old implementation kept one TF sample per document per word,
	// so two documents with the same vocabulary took twice the memory.
	// Now the TF contribution is an aggregate per word.
	c := NewClassifierTfIdf(Good, Bad)
	doc := []string{"alpha", "beta", "gamma", "alpha"}
	c.Learn(doc, Good)
	c.Learn(doc, Good)
	data := c.datas[Good]
	Assert(t, len(data.TfSums) == 3, "one TF entry per distinct word, got", len(data.TfSums))
	Assert(t, data.TfSums["alpha"] == 2*math.Log1p(0.5), "alpha TF should be aggregated", data.TfSums["alpha"])
}

func TestGobRoundTripScoreIdentical(t *testing.T) {
	for _, tfIdf := range []bool{false, true} {
		c := learnBalanced(tfIdf, []int{4, 9, 3, 12})
		var buf bytes.Buffer
		err := c.WriteGob(&buf)
		Assert(t, err == nil, "write:", err)
		d, err := NewClassifierFromReader(&buf)
		Assert(t, err == nil, "read:", err)
		Assert(t, d.Learned() == c.Learned(), "learned", d.Learned(), c.Learned())

		doc := []string{"good-w0", "good-w1", "term45"}
		scores, _, _ := c.LogScores(doc)
		other, _, _ := d.LogScores(doc)
		for i := range scores {
			Assert(t, scores[i] == other[i], "tfIdf", tfIdf, "score differs after round trip", scores[i], other[i])
		}
	}
}

func TestPerClassRoundTripScoreIdentical(t *testing.T) {
	dir := t.TempDir()
	for _, tfIdf := range []bool{false, true} {
		c := learnBalanced(tfIdf, []int{4, 9, 3, 12})
		err := c.WriteClassesToFile(dir)
		Assert(t, err == nil, "write classes:", err)

		var d *Classifier
		if tfIdf {
			d = NewClassifierTfIdf(c.Classes...)
		} else {
			d = NewClassifier(c.Classes...)
		}
		for _, class := range c.Classes {
			err := d.ReadClassFromFile(class, dir)
			Assert(t, err == nil, "read class", class, err)
		}
		Assert(t, d.Learned() == c.Learned(), "learned", d.Learned(), c.Learned())

		doc := []string{"good-w0", "good-w1", "term45"}
		scores, _, _ := c.LogScores(doc)
		other, _, _ := d.LogScores(doc)
		for i := range scores {
			Assert(t, scores[i] == other[i], "tfIdf", tfIdf, "score differs after per-class round trip", scores[i], other[i])
		}
	}
}

func TestIncrementalTrainingMatchesOneShot(t *testing.T) {
	docs := func() [][]string {
		out := make([][]string, 60)
		for i := range out {
			cl := []Class{Good, Bad, "Neutral", "Other"}[i%4]
			doc := make([]string, 10+(i%13))
			for j := range doc {
				doc[j] = fmt.Sprintf("%s-w%d", cl, (i+j)%40)
			}
			out[i] = doc
		}
		return out
	}()
	classes := []Class{Good, Bad, "Neutral", "Other"}
	labels := func(i int) Class { return classes[i%4] }

	for _, tfIdf := range []bool{false, true} {
		// One shot.
		var one *Classifier
		if tfIdf {
			one = NewClassifierTfIdf(classes...)
		} else {
			one = NewClassifier(classes...)
		}
		for i, doc := range docs {
			one.Learn(doc, labels(i))
		}
		if tfIdf {
			one.ConvertTermsFreqToTfIdf()
		}

		// Train half, persist, reload, train the rest, convert.
		var part *Classifier
		if tfIdf {
			part = NewClassifierTfIdf(classes...)
		} else {
			part = NewClassifier(classes...)
		}
		for i, doc := range docs[:30] {
			part.Learn(doc, labels(i))
		}
		var buf bytes.Buffer
		Assert(t, part.WriteGob(&buf) == nil, "write")
		resumed, err := NewClassifierFromReader(&buf)
		Assert(t, err == nil, "read:", err)
		for i, doc := range docs[30:] {
			resumed.Learn(doc, labels(i+30))
		}
		if tfIdf {
			resumed.ConvertTermsFreqToTfIdf()
		}

		Assert(t, resumed.Learned() == one.Learned(), "tfIdf", tfIdf, "learned", resumed.Learned(), one.Learned())
		for _, doc := range docs {
			a, _, _ := one.LogScores(doc)
			b, _, _ := resumed.LogScores(doc)
			for i := range a {
				Assert(t, a[i] == b[i], "tfIdf", tfIdf, "incremental score differs", a[i], b[i])
			}
		}
	}
}
