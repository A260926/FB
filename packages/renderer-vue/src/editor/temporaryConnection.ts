import { inject, provide, ref, Ref, shallowReactive, shallowRef, ShallowRef, watch } from "vue";
import { AbstractNode, Connection, Graph, IConnection, NodeInterface } from "@baklavajs/core";
import { ITemporaryConnection, TemporaryConnectionState } from "../connection/connection";
import { useGraph, useViewModel } from "../utility";
import { COMMIT_TRANSACTION_COMMAND, START_TRANSACTION_COMMAND } from "../history";

const TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL = Symbol();

export interface ITransferConnectionPreview {
    /** Output interface whose connections are being transferred */
    from: NodeInterface;
    /** Output interface currently hovered, if any */
    to?: NodeInterface;
    /** Snapshot of the connections that will be transferred on drop */
    connections: Connection[];
    status: TemporaryConnectionState;
    mx?: number;
    my?: number;
}

export interface ITemporaryConnectionHandler {
    hoveredOver: (ni: NodeInterface | undefined) => void;
    temporaryConnection: Ref<ITemporaryConnection | null>;
    transferConnection: Ref<ITransferConnectionPreview | null>;
}

export function provideTemporaryConnection() {
    const { graph } = useGraph();
    const { viewModel } = useViewModel();

    const temporaryConnection = ref<ITemporaryConnection | null>(null) as Ref<ITemporaryConnection | null>;
    // shallow refs: interfaces and connections must keep their identity, a deep
    // reactive wrapper would break the === comparisons against the graph's objects
    const transferConnection = shallowRef<ITransferConnectionPreview | null>(null);
    const hoveringOver = shallowRef<NodeInterface | null>(null) as ShallowRef<NodeInterface | null>;

    const transferToken = Symbol("TransferConnectionPreview");
    let transferGuardGraph: Graph | null = null;

    const onMouseMove = (ev: MouseEvent) => {
        if (temporaryConnection.value) {
            temporaryConnection.value.mx = ev.offsetX / graph.value.scaling - graph.value.panning.x;
            temporaryConnection.value.my = ev.offsetY / graph.value.scaling - graph.value.panning.y;
        }
        if (transferConnection.value) {
            transferConnection.value.mx = ev.offsetX / graph.value.scaling - graph.value.panning.x;
            transferConnection.value.my = ev.offsetY / graph.value.scaling - graph.value.panning.y;
        }
    };

    const removeTransferGuards = () => {
        if (transferGuardGraph) {
            transferGuardGraph.events.addConnection.unsubscribe(transferToken);
            transferGuardGraph.events.removeConnection.unsubscribe(transferToken);
            transferGuardGraph.events.removeNode.unsubscribe(transferToken);
            transferGuardGraph.nodeEvents.removeOutput.unsubscribe(transferToken);
            transferGuardGraph = null;
        }
    };

    /** Ends the transfer preview without touching the graph (Escape, pointercancel, invalidation) */
    const cancelTransfer = () => {
        removeTransferGuards();
        transferConnection.value = null;
    };

    const addTransferGuards = (g: Graph) => {
        transferGuardGraph = g;
        // any change to the source's own set of connections invalidates the whole gesture
        const invalidateOnSourceChange = (c: IConnection) => {
            const t = transferConnection.value;
            if (t && (c.from === t.from || c.to === t.from)) {
                cancelTransfer();
            }
        };
        g.events.addConnection.subscribe(transferToken, invalidateOnSourceChange);
        g.events.removeConnection.subscribe(transferToken, invalidateOnSourceChange);
        g.events.removeNode.subscribe(transferToken, (n: AbstractNode) => {
            if (transferConnection.value && n.id === transferConnection.value.from.nodeId) {
                cancelTransfer();
            }
        });
        g.nodeEvents.removeOutput.subscribe(transferToken, (intf: NodeInterface) => {
            if (transferConnection.value && intf === transferConnection.value.from) {
                cancelTransfer();
            }
        });
    };

    const onMouseDown = (ev?: MouseEvent) => {
        if (hoveringOver.value) {
            if (temporaryConnection.value || transferConnection.value) {
                // onMouseUp();
                // for creating connections with clicking instead of dragging
                return;
            }

            if (ev?.shiftKey && !hoveringOver.value.isInput) {
                // shift+drag on an output interface: move the whole bundle of
                // connections to another output interface
                const from = hoveringOver.value;
                transferConnection.value = shallowReactive({
                    from,
                    connections: graph.value.connections.filter((c) => c.from === from),
                    status: TemporaryConnectionState.NONE,
                });
                addTransferGuards(graph.value);
                return;
            }

            // if this interface is an input and already has a connection
            // to it, remove the connection and make it temporary
            const connection = graph.value.connections.find((c) => c.to === hoveringOver.value);
            if (hoveringOver.value.isInput && connection) {
                temporaryConnection.value = {
                    status: TemporaryConnectionState.NONE,
                    from: connection.from,
                };
                graph.value.removeConnection(connection);
            } else {
                temporaryConnection.value = {
                    status: TemporaryConnectionState.NONE,
                    from: hoveringOver.value,
                };
            }

            temporaryConnection.value.mx = undefined;
            temporaryConnection.value.my = undefined;
        }
    };

    const onMouseUp = () => {
        if (transferConnection.value) {
            const source = transferConnection.value.from;
            const target = hoveringOver.value;
            cancelTransfer();
            if (target && !target.isInput) {
                // the destination is re-validated at this point by the graph;
                // the transaction makes the whole bundle a single history entry
                const commandHandler = viewModel.value.commandHandler;
                commandHandler.executeCommand(START_TRANSACTION_COMMAND);
                graph.value.transferOutputConnections(source, target);
                commandHandler.executeCommand(COMMIT_TRANSACTION_COMMAND);
            }
            return;
        }
        if (temporaryConnection.value && hoveringOver.value) {
            if (temporaryConnection.value.from === hoveringOver.value) {
                // for creating connections with clicking instead of dragging
                return;
            }

            graph.value.addConnection(temporaryConnection.value.from, temporaryConnection.value.to!);
        }
        temporaryConnection.value = null;
    };

    const hoveredOver = (ni: NodeInterface | undefined) => {
        hoveringOver.value = ni ?? null;
        if (transferConnection.value) {
            const t = transferConnection.value;
            if (ni && !ni.isInput && ni !== t.from) {
                t.to = ni;
                const allowed = t.connections.every((c) => {
                    const res = graph.value.checkConnection(ni, c.to);
                    return (
                        res.connectionAllowed &&
                        res.connectionsInDanger.every((d) => t.connections.some((tc) => tc.id === d.id))
                    );
                });
                t.status = allowed ? TemporaryConnectionState.ALLOWED : TemporaryConnectionState.FORBIDDEN;
            } else {
                t.to = undefined;
                t.status = TemporaryConnectionState.NONE;
            }
            return;
        }
        if (ni && temporaryConnection.value) {
            temporaryConnection.value.to = ni;
            const checkConnectionResult = graph.value.checkConnection(
                temporaryConnection.value.from,
                temporaryConnection.value.to,
            );
            temporaryConnection.value.status = checkConnectionResult.connectionAllowed
                ? TemporaryConnectionState.ALLOWED
                : TemporaryConnectionState.FORBIDDEN;

            if (checkConnectionResult.connectionAllowed) {
                const ids = checkConnectionResult.connectionsInDanger.map((c) => c.id);
                graph.value.connections.forEach((c) => {
                    if (ids.includes(c.id)) {
                        c.isInDanger = true;
                    }
                });
            }
        } else if (!ni && temporaryConnection.value) {
            temporaryConnection.value.to = undefined;
            temporaryConnection.value.status = TemporaryConnectionState.NONE;
            graph.value.connections.forEach((c) => {
                c.isInDanger = false;
            });
        }
    };

    // switching the displayed graph invalidates an in-progress transfer
    watch(graph, () => cancelTransfer(), { flush: "sync" });

    provide<ITemporaryConnectionHandler>(TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL, {
        temporaryConnection,
        transferConnection,
        hoveredOver,
    });

    return {
        temporaryConnection,
        transferConnection,
        onMouseMove,
        onMouseDown,
        onMouseUp,
        hoveredOver,
        cancelTransfer,
    };
}

export function useTemporaryConnection() {
    const temporaryConnection = inject<ITemporaryConnectionHandler>(TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL);
    if (!temporaryConnection) {
        throw new Error("useTemporaryConnection must be used within a BaklavaEditor");
    }
    return temporaryConnection;
}
