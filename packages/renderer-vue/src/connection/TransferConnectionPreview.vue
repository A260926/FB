<template>
    <connection-view
        v-for="line in lines"
        :key="line.id"
        :x1="line.x1"
        :y1="line.y1"
        :x2="line.x2"
        :y2="line.y2"
        :state="status"
        is-temporary
    />
</template>

<script lang="ts">
import { computed, defineComponent, PropType } from "vue";

import ConnectionView from "./ConnectionView.vue";
import { getDomElements } from "./domResolver";
import { getPortCoordinates } from "./portCoordinates";
import type { ITransferConnectionPreview } from "../editor/temporaryConnection";

export default defineComponent({
    components: {
        "connection-view": ConnectionView,
    },
    props: {
        preview: {
            type: Object as PropType<ITransferConnectionPreview>,
            required: true,
        },
    },
    setup(props) {
        const status = computed(() => props.preview.status);

        const lines = computed(() => {
            const hovered = props.preview.to ? getPortCoordinates(getDomElements(props.preview.to)) : null;
            return props.preview.connections.map((c) => {
                const end = getPortCoordinates(getDomElements(c.to));
                const start: [number, number] = hovered ?? [
                    props.preview.mx ?? end[0],
                    props.preview.my ?? end[1],
                ];
                return {
                    id: c.id,
                    x1: end[0],
                    y1: end[1],
                    x2: start[0],
                    y2: start[1],
                };
            });
        });

        return { lines, status };
    },
});
</script>
