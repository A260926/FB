type QChild = {
  type: "child";
  funcs: Array<Function | Array<any> | QChild>;
};

// A lifecycle lives for one resolve/navigate run. It is shared by the nested
// queues of that run so that destroying the router can stop the whole run at
// an async boundary. `settled` means the run already reached its terminal
// step and any further callback from a hook is a duplicate.
export function isLifecycleAlive(context: any): boolean {
  const lifecycle = context && context.__lifecycle;
  if (!lifecycle) return true;
  return !lifecycle.cancelled && !lifecycle.settled;
}

export default function Q(
  funcs: Array<Function | Array<any> | QChild>,
  c?: any,
  done?: Function
) {
  const context = c || {};
  let idx = 0;

  (function next() {
    if (!isLifecycleAlive(context)) {
      return;
    }
    if (!funcs[idx]) {
      if (done) {
        done(context);
      }
      return;
    }
    if (Array.isArray(funcs[idx])) {
      funcs.splice(
        idx,
        1,
        ...(funcs[idx][0](context) ? funcs[idx][1] : funcs[idx][2])
      );
      next();
    } else {
      // console.log(funcs[idx].name + " / " + JSON.stringify(context));
      // console.log(funcs[idx].name);
      let continuationCalled = false;
      (funcs[idx] as Function)(context, (moveForward) => {
        // Calling the same hook callback twice must not advance the queue
        // twice, nor restart it after the lifecycle has been terminated.
        if (continuationCalled) {
          return;
        }
        continuationCalled = true;
        if (!isLifecycleAlive(context)) {
          return;
        }
        if (typeof moveForward === "undefined" || moveForward === true) {
          idx += 1;
          next();
        } else if (done) {
          done(context);
        }
      });
    }
  })();
}

Q.if = function (condition: Function, one, two) {
  if (!Array.isArray(one)) one = [one];
  if (!Array.isArray(two)) two = [two];
  return [condition, one, two];
};
