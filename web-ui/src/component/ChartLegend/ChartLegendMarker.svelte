<script lang="ts">
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';

    let { color, opacity = 1 }: { color: string; opacity?: number } = $props();
</script>

<span class="chart-legend-marker" style:color style:opacity aria-hidden="true">
    <SvgIcon name="mdi:check-circle" size="100%" />
</span>

<style>
    .chart-legend-marker { display:inline-flex; width:0.9rem; height:0.9rem; flex:0 0 auto; align-items:center; justify-content:center; font-size:0.9rem; }
</style>
