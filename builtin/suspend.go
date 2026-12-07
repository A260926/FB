package builtin

// Suspend is the marker returned by a suspendable host function
// (registered with expr.SuspendFunction) when the host cannot produce a
// result immediately and asks the application event loop to resolve the
// request later.
//
// Token is application data: it identifies the pending request to the host
// application. The Expr engine never inspects, serializes or sends Token
// anywhere; it is handed back unchanged to the continuation via
// Continuation.Token. Token may be any comparable or non-comparable value
// (for example a request id, a channel, or a struct carrying routing data).
type Suspend struct {
	Token any
}

// SuspendFunc is the signature of a suspendable host function.
//
// The function receives the already evaluated arguments, exactly like a
// regular Function. It must return one of:
//
//   - value, nil, nil: a normal result; execution continues with value as
//     the call result, identical to a synchronous Function;
//   - nil, &Suspend{Token: ...}, nil: execution is suspended at this call.
//     The engine preserves the full evaluation state and returns a
//     Continuation carrying the token. The application later resumes the
//     continuation with the successful value or an error;
//   - nil, nil, err: the call failed; the error is attributed to the call
//     site and propagates like an error returned by a regular Function.
//
// A SuspendFunc must not block waiting for the result itself: suspension is
// the explicit hand-off mechanism. No goroutine is kept per waiting rule.
type SuspendFunc func(args ...any) (value any, suspend *Suspend, err error)
