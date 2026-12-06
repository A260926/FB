import { QContext } from "../../index";

export default function waitingList(context: QContext) {
  // The queue reached its end; a hook callback arriving later is a duplicate.
  context.instance.__markAsClean(context);
}
