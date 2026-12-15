<script lang="ts">
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import EnergyDatePickerArrows from './EnergyDatePickerArrows.svelte';
    import type { EnergyData } from '@/types/energy';
    import { formatEnergyDate } from '@/utils/energyDate';
    let { data }: { data: EnergyData } = $props();
    const dateLabel = $derived.by(() => {
        const first = formatEnergyDate(data.range.start, data.timeZone), last = formatEnergyDate(data.range.end.getTime() - 1, data.timeZone);
        return first === last ? first : `${first} – ${last}`;
    });
</script>
<div class="energy-date-picker">
    <SvgIcon name="mdi:calendar" />
    <span class="date-label">{dateLabel}</span>
    <EnergyDatePickerArrows />
</div>
<style>
    .energy-date-picker { display:flex; width:100%; min-width:0; min-height:3rem; padding:0.75rem; align-items:center; gap:0.75rem; border:1px solid var(--screen-tile-border); border-radius:var(--screen-card-border-radius); background:var(--screen-tile-background); color:var(--screen-text-primary); font-size:0.875rem; }
    .date-label { min-width:0; flex:1; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
</style>
