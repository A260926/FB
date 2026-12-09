package regression

import (
	"errors"
	"fmt"
	"strconv"
	"strings"
)

var (
	// ErrNotEnoughData signals that there weren't enough datapoint to train the model.
	ErrNotEnoughData = errors.New("not enough data points")
	// ErrTooManyVars signals that there are too many variables for the number of observations being made.
	ErrTooManyVars = errors.New("not enough observations to support this many variables")
	// ErrRegressionRun signals that the Run method has already been called on the trained dataset.
	ErrRegressionRun = errors.New("regression has already been run")
)

// Regression is the exposed data structure for interacting with the API.
type Regression struct {
	names             describe
	data              []*dataPoint
	coeff             map[int]float64
	R2                float64
	Varianceobserved  float64
	VariancePredicted float64
	initialised       bool
	Formula           string
	crosses           []featureCross
	hasRun            bool
}

type dataPoint struct {
	Observed  float64
	Variables []float64
	Predicted float64
	Error     float64
}

type describe struct {
	obs  string
	vars map[int]string
}

// DataPoints is a slice of *dataPoint
// This type allows for easier construction of training data points.
type DataPoints []*dataPoint

// DataPoint creates a well formed *datapoint used for training.
func DataPoint(obs float64, vars []float64) *dataPoint {
	return &dataPoint{Observed: obs, Variables: vars}
}

// Predict updates the "Predicted" value for the inputed features.
func (r *Regression) Predict(vars []float64) (float64, error) {
	if !r.initialised {
		return 0, ErrNotEnoughData
	}

	// apply any features crosses to vars
	for _, cross := range r.crosses {
		vars = append(vars, cross.Calculate(vars)...)
	}

	p := r.Coeff(0)
	for j := 1; j < len(r.data[0].Variables)+1; j++ {
		p += r.Coeff(j) * vars[j-1]
	}
	return p, nil
}

// SetObserved sets the name of the observed value.
func (r *Regression) SetObserved(name string) {
	r.names.obs = name
}

// GetObserved gets the name of the observed value.
func (r *Regression) GetObserved() string {
	return r.names.obs
}

// SetVar sets the name of variable i.
func (r *Regression) SetVar(i int, name string) {
	if len(r.names.vars) == 0 {
		r.names.vars = make(map[int]string, 5)
	}
	r.names.vars[i] = name
}

// GetVar gets the name of variable i
func (r *Regression) GetVar(i int) string {
	x := r.names.vars[i]
	if x == "" {
		s := []string{"X", strconv.Itoa(i)}
		return strings.Join(s, "")
	}
	return x
}

// AddCross registers a feature cross to be applied to the data points.
func (r *Regression) AddCross(cross featureCross) {
	r.crosses = append(r.crosses, cross)
}

// Train the regression with some data points.
func (r *Regression) Train(d ...*dataPoint) {
	r.data = append(r.data, d...)
	if len(r.data) > 2 {
		r.initialised = true
	}
}

// Apply any feature crosses, generating new observations and updating the data points, as well as
// populating variable names for the feature crosses.
// this should only be run once, as part of Run().
func (r *Regression) applyCrosses() {
	unusedVariableIndexCursor := len(r.data[0].Variables)
	for _, point := range r.data {
		for _, cross := range r.crosses {
			point.Variables = append(point.Variables, cross.Calculate(point.Variables)...)
		}
	}

	if len(r.names.vars) == 0 {
		r.names.vars = make(map[int]string, 5)
	}
	for _, cross := range r.crosses {
		unusedVariableIndexCursor += cross.ExtendNames(r.names.vars, unusedVariableIndexCursor)
	}
}

// Run determines if there is enough data present to run the regression
// and whether or not the training has already been completed.
// Once the above checks have passed feature crosses are applied if any
// and the model is trained using QR decomposition.
func (r *Regression) Run() error {
	if !r.initialised {
		return ErrNotEnoughData
	}
	if r.hasRun {
		return ErrRegressionRun
	}

	//apply any features crosses
	r.applyCrosses()
	r.hasRun = true

	observations := len(r.data)
	numOfvars := len(r.data[0].Variables)

	if observations < (numOfvars + 1) {
		return ErrTooManyVars
	}

	// Lay out the augmented design matrix [1, X | y] in one flat row-major
	// buffer. The solver normalizes each feature column before factorizing,
	// so changing the units of any feature (or of the observations) only
	// rescales the matching coefficient: the fitted values and R² come out
	// identical regardless of the units the data is recorded in.
	numFeatures := numOfvars + 1 // intercept column plus the variables
	stride := numFeatures + 1    // one extra column for the observations
	a := make([]float64, observations*stride)
	for i := 0; i < observations; i++ {
		row := i * stride
		a[row] = 1
		for j := 0; j < numOfvars; j++ {
			a[row+1+j] = r.data[i].Variables[j]
		}
		a[row+numFeatures] = r.data[i].Observed
	}

	c := leastSquares(a, observations, numFeatures)

	// Output the regression results
	r.coeff = make(map[int]float64, numFeatures)
	for i, val := range c {
		r.coeff[i] = val
		if i == 0 {
			r.Formula = fmt.Sprintf("Predicted = %.4f", val)
		} else {
			r.Formula += fmt.Sprintf(" + %v*%.4f", r.GetVar(i-1), val)
		}
	}

	r.calcPredicted()
	r.calcVariance()
	r.calcR2()
	return nil
}

// Coeff returns the calculated coefficient for variable i.
func (r *Regression) Coeff(i int) float64 {
	if len(r.coeff) == 0 {
		return 0
	}
	return r.coeff[i]
}

// GetCoeffs returns the calculated coefficients. The element at index 0 is the offset.
func (r *Regression) GetCoeffs() []float64 {
	if len(r.coeff) == 0 {
		return nil
	}
	coeffs := make([]float64, len(r.coeff))
	for i := range coeffs {
		coeffs[i] = r.coeff[i]
	}
	return coeffs
}

func (r *Regression) calcPredicted() {
	for i := range r.data {
		// The cross features are already part of the stored variables, so
		// predict straight from them instead of re-running the crosses.
		vars := r.data[i].Variables
		p := r.Coeff(0)
		for j := range vars {
			p += r.Coeff(j+1) * vars[j]
		}
		r.data[i].Predicted = p
		r.data[i].Error = p - r.data[i].Observed
	}
}

func (r *Regression) calcVariance() {
	observations := len(r.data)
	var obtotal, prtotal, obvar, prvar float64
	for i := 0; i < observations; i++ {
		obtotal += r.data[i].Observed
		prtotal += r.data[i].Predicted
	}
	obaverage := obtotal / float64(observations)
	praverage := prtotal / float64(observations)

	for i := 0; i < observations; i++ {
		obdev := r.data[i].Observed - obaverage
		prdev := r.data[i].Predicted - praverage
		obvar += obdev * obdev
		prvar += prdev * prdev
	}
	r.Varianceobserved = obvar / float64(observations)
	r.VariancePredicted = prvar / float64(observations)
}

func (r *Regression) calcR2() {
	r.R2 = r.VariancePredicted / r.Varianceobserved
}

func (r *Regression) calcResiduals() string {
	var b strings.Builder
	b.WriteString("Residuals:\nobserved|\tPredicted|\tResidual\n")
	for _, d := range r.data {
		fmt.Fprintf(&b, "%.2f|\t%.2f|\t%.2f\n", d.Observed, d.Predicted, d.Observed-d.Predicted)
	}
	b.WriteString("\n")
	return b.String()
}

// String satisfies the stringer interface to display a dataPoint as a string.
func (d *dataPoint) String() string {
	var b strings.Builder
	fmt.Fprintf(&b, "%.2f", d.Observed)
	for _, v := range d.Variables {
		fmt.Fprintf(&b, "|\t%.2f", v)
	}
	return b.String()
}

// String satisfies the stringer interface to display a regression as a string.
func (r *Regression) String() string {
	if !r.initialised {
		return ErrNotEnoughData.Error()
	}
	var b strings.Builder
	fmt.Fprintf(&b, "%v", r.GetObserved())
	for i := 0; i < len(r.names.vars); i++ {
		fmt.Fprintf(&b, "|\t%v", r.GetVar(i))
	}
	b.WriteString("\n")
	for _, d := range r.data {
		fmt.Fprintf(&b, "%v\n", d)
	}
	fmt.Println(r.calcResiduals())
	fmt.Fprintf(&b, "\nN = %v\nVariance observed = %v\nVariance Predicted = %v", len(r.data), r.Varianceobserved, r.VariancePredicted)
	fmt.Fprintf(&b, "\nR2 = %v\n", r.R2)
	return b.String()
}

// MakeDataPoints makes a `[]*dataPoint` from a `[][]float64`. The expected fomat for the input is a row-major [][]float64.
// That is to say the first slice represents a row, and the second represents the cols.
// Furthermore it is expected that all the col slices are of the same length.
// The obsIndex parameter indicates which column should be used
func MakeDataPoints(a [][]float64, obsIndex int) []*dataPoint {
	if obsIndex != 0 && obsIndex != len(a[0])-1 {
		return perverseMakeDataPoints(a, obsIndex)
	}

	retVal := make([]*dataPoint, 0, len(a))
	if obsIndex == 0 {
		for _, r := range a {
			retVal = append(retVal, DataPoint(r[0], r[1:]))
		}
		return retVal
	}

	// otherwise the observation is expected to be the last col
	last := len(a[0]) - 1
	for _, r := range a {
		retVal = append(retVal, DataPoint(r[last], r[:last]))
	}
	return retVal
}

func perverseMakeDataPoints(a [][]float64, obsIndex int) []*dataPoint {
	retVal := make([]*dataPoint, 0, len(a))
	for _, r := range a {
		obs := r[obsIndex]
		others := make([]float64, 0, len(r)-1)
		for i, c := range r {
			if i == obsIndex {
				continue
			}
			others = append(others, c)
		}
		retVal = append(retVal, DataPoint(obs, others))
	}
	return retVal
}
