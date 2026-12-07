import { bless } from "./blessing"
import { ControllerConstructor } from "./controller"

export interface Definition {
  identifier: string
  controllerConstructor: ControllerConstructor
}

export type LazyLoader = (
  identifier: string
) => ControllerConstructor | null | undefined | Promise<ControllerConstructor | null | undefined>

export function blessDefinition(definition: Definition): Definition {
  return {
    identifier: definition.identifier,
    controllerConstructor: bless(definition.controllerConstructor),
  }
}
