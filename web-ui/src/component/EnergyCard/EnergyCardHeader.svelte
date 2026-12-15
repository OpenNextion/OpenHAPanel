<script lang="ts">
    import { _, locale } from 'svelte-i18n';
    import { formatEnergy } from '@/services/energyModel';

    let { title, total, compact = false }: { title: string; total?: number; cost?: number; currency?: string; compact?: boolean } = $props();
    const totalLabel = $derived(total !== undefined && Number.isFinite(total) && total > 0 ? formatEnergy(total, 'kWh', $locale || 'en') : undefined);
</script>

<div class="energy-card-header" class:compact>
    <strong class="energy-title">{title}</strong>
    {#if totalLabel}
        <div class="energy-metrics">
            {#if totalLabel}<span class="energy-total" title={`${$_('page.screen.energyTotal')}: ${totalLabel}`}>{totalLabel}</span>{/if}
        </div>
    {/if}
</div>

<style>
    .energy-card-header { display:flex; box-sizing:border-box; width:100%; min-width:0; align-items:center; gap:0.5rem; }
    .energy-title { min-width:0; margin-right:auto; overflow:hidden; font-size:1.15rem; font-weight:400; text-overflow:ellipsis; white-space:nowrap; }
    .energy-metrics { display:flex; min-width:0; flex:0 0 auto; align-items:center; gap:0.5rem; }
    .compact .energy-title { font-size:0.875rem; }
    .energy-total { flex:0 0 auto; padding:0.125rem 0.5rem; border:1px solid var(--screen-tile-border); border-radius:0.5rem; color:var(--screen-text-primary); font-size:0.8rem; line-height:1.4; white-space:nowrap; }
    .compact .energy-total { padding-inline:0.375rem; font-size:0.65rem; }
</style>
