import { inject, provide, ref, Ref, watch } from "vue";
import { Connection, Graph, IConnection, NodeInterface } from "@baklavajs/core";
import { ITemporaryConnection, TemporaryConnectionState } from "../connection/connection";
import { COMMIT_TRANSACTION_COMMAND, START_TRANSACTION_COMMAND } from "../history";
import { useGraph, useViewModel } from "../utility";

const TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL = Symbol();

export interface IOutputTransfer {
    /** Output interface whose connections are being transferred */
    source: NodeInterface;
    /** Snapshot of the source's connections, taken when the drag started */
    connections: Connection[];
    /** Output interface the connections would be transferred to (set while hovering over one) */
    target?: NodeInterface;
    status: TemporaryConnectionState;
    mx?: number;
    my?: number;
}

export interface ITemporaryConnectionHandler {
    hoveredOver: (ni: NodeInterface | undefined) => void;
    temporaryConnection: Ref<ITemporaryConnection | null>;
    outputTransfer: Ref<IOutputTransfer | null>;
}

export function provideTemporaryConnection() {
    const { graph } = useGraph();
    const { viewModel } = useViewModel();

    const temporaryConnection = ref<ITemporaryConnection | null>(null) as Ref<ITemporaryConnection | null>;
    const hoveringOver = ref<NodeInterface | null>(null) as Ref<NodeInterface | null>;
    const outputTransfer = ref<IOutputTransfer | null>(null) as Ref<IOutputTransfer | null>;

    const outputTransferToken = Symbol("OutputTransferToken");
    let outputTransferGraph: Graph | null = null;
    let stopOutputTransferGraphWatch: (() => void) | null = null;

    const onMouseMove = (ev: MouseEvent) => {
        if (temporaryConnection.value) {
            temporaryConnection.value.mx = ev.offsetX / graph.value.scaling - graph.value.panning.x;
            temporaryConnection.value.my = ev.offsetY / graph.value.scaling - graph.value.panning.y;
        }
        if (outputTransfer.value) {
            outputTransfer.value.mx = ev.offsetX / graph.value.scaling - graph.value.panning.x;
            outputTransfer.value.my = ev.offsetY / graph.value.scaling - graph.value.panning.y;
        }
    };

    const onMouseDown = (ev?: Pick<MouseEvent, "shiftKey">) => {
        if (hoveringOver.value) {
            if (temporaryConnection.value || outputTransfer.value) {
                // onMouseUp();
                // for creating connections with clicking instead of dragging
                return;
            }

            // Shift+drag on an output interface starts an output transfer:
            // the whole bundle of connections is moved to another output interface
            if (ev?.shiftKey && hoveringOver.value.isInput === false) {
                startOutputTransfer(hoveringOver.value);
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
        if (outputTransfer.value) {
            const transfer = outputTransfer.value;
            const transferGraph = outputTransferGraph!;
            const target = hoveringOver.value && hoveringOver.value.isInput === false ? hoveringOver.value : undefined;
            endOutputTransfer();
            if (target) {
                // wrap the transfer in a transaction, so the whole bundle
                // becomes a single entry in the history
                viewModel.value.commandHandler.executeCommand(START_TRANSACTION_COMMAND);
                transferGraph.transferOutputConnections(transfer.source, target);
                viewModel.value.commandHandler.executeCommand(COMMIT_TRANSACTION_COMMAND);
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

    const onPointerCancel = () => {
        cancelOutputTransfer();
    };

    const hoveredOver = (ni: NodeInterface | undefined) => {
        hoveringOver.value = ni ?? null;
        if (outputTransfer.value) {
            updateOutputTransferTarget();
        } else if (ni && temporaryConnection.value) {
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

    const startOutputTransfer = (source: NodeInterface) => {
        const g = graph.value;
        outputTransferGraph = g;
        outputTransfer.value = {
            source,
            connections: g.connections.filter((c) => c.from === source),
            target: undefined,
            status: TemporaryConnectionState.NONE,
            mx: undefined,
            my: undefined,
        };

        // Any change to the source's connections, the removal of the source interface
        // or switching the displayed graph invalidates the whole drag.
        g.events.addConnection.subscribe(outputTransferToken, invalidateOnSourceConnectionChange);
        g.events.removeConnection.subscribe(outputTransferToken, invalidateOnSourceConnectionChange);
        g.events.removeNode.subscribe(outputTransferToken, invalidateOnNodeRemoved);
        g.nodeEvents.removeOutput.subscribe(outputTransferToken, invalidateOnOutputRemoved);
        stopOutputTransferGraphWatch = watch(graph, () => cancelOutputTransfer(), { flush: "sync" });
    };

    const endOutputTransfer = () => {
        if (outputTransferGraph) {
            outputTransferGraph.events.addConnection.unsubscribe(outputTransferToken);
            outputTransferGraph.events.removeConnection.unsubscribe(outputTransferToken);
            outputTransferGraph.events.removeNode.unsubscribe(outputTransferToken);
            outputTransferGraph.nodeEvents.removeOutput.unsubscribe(outputTransferToken);
            outputTransferGraph = null;
        }
        if (stopOutputTransferGraphWatch) {
            stopOutputTransferGraphWatch();
            stopOutputTransferGraphWatch = null;
        }
        outputTransfer.value = null;
    };

    const cancelOutputTransfer = () => {
        endOutputTransfer();
    };

    const invalidateOnSourceConnectionChange = (c: IConnection) => {
        if (outputTransfer.value && c.from === outputTransfer.value.source) {
            cancelOutputTransfer();
        }
    };

    const invalidateOnNodeRemoved = (node: { id: string }) => {
        if (outputTransfer.value && node.id === outputTransfer.value.source.nodeId) {
            cancelOutputTransfer();
        }
    };

    const invalidateOnOutputRemoved = (intf: NodeInterface) => {
        if (outputTransfer.value && intf === outputTransfer.value.source) {
            cancelOutputTransfer();
        }
    };

    const updateOutputTransferTarget = () => {
        const transfer = outputTransfer.value;
        if (!transfer) {
            return;
        }
        const ni = hoveringOver.value;
        transfer.target = ni && ni.isInput === false ? ni : undefined;
        transfer.status = getOutputTransferStatus(transfer);
    };

    const getOutputTransferStatus = (transfer: IOutputTransfer): TemporaryConnectionState => {
        const target = transfer.target;
        if (!target || target === transfer.source) {
            return TemporaryConnectionState.NONE;
        }
        const allowed = transfer.connections.every((connection) => {
            const result = graph.value.checkConnection(target, connection.to);
            return (
                result.connectionAllowed &&
                result.connectionsInDanger.every((c) => transfer.connections.some((t) => t.id === c.id))
            );
        });
        return allowed ? TemporaryConnectionState.ALLOWED : TemporaryConnectionState.FORBIDDEN;
    };

    provide<ITemporaryConnectionHandler>(TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL, {
        temporaryConnection,
        outputTransfer,
        hoveredOver,
    });

    return {
        temporaryConnection,
        outputTransfer,
        onMouseMove,
        onMouseDown,
        onMouseUp,
        onPointerCancel,
        hoveredOver,
        cancelOutputTransfer,
    };
}

export function useTemporaryConnection() {
    const temporaryConnection = inject<ITemporaryConnectionHandler>(TEMPORARY_CONNECTION_HANDLER_INJECTION_SYMBOL);
    if (!temporaryConnection) {
        throw new Error("useTemporaryConnection must be used within a BaklavaEditor");
    }
    return temporaryConnection;
}
