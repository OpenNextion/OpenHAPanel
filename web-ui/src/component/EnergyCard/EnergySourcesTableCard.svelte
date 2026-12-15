<script lang="ts">
    import { _, locale } from 'svelte-i18n';
    import { haRegistryStore } from '@/stores/haRegistry';
    import { deviceStore } from '@/stores/device';
    import type { EnergyData } from '@/types/energy';
    import { formatEnergy } from '@/services/energyModel';
    import { buildEnergySourcesTable, resolveSourcesTableColors, sourceTableColorKey, sourceTableColorVariable, type EnergySourceTableGroup, type EnergySourceTableRow } from '@/services/energySourcesTableModel';
    import { DEFAULT_ENERGY_SOURCE_TYPES } from '@/constant/screenCardDefaults';
    import { hasEnergyCosts } from '@/services/energyCosts';
    let { data, types = [...DEFAULT_ENERGY_SOURCE_TYPES], totalsOnly = false, compact = false }: { data: EnergyData; types?: string[]; totalsOnly?: boolean; compact?: boolean } = $props();
    const groups = $derived.by(() => {
        const next = buildEnergySourcesTable(data, types, $haRegistryStore.statesById, $haRegistryStore.entities);
        return next.some((group) => group.rows.length) ? next : [];
    });
    const showCosts = $derived(hasEnergyCosts(data.sources, types));
    const portrait = $derived(compact && $deviceStore.screenRotation.rotation !== 90);
    let palette = $state<Record<string, string>>({});
    type TableColor = Pick<EnergySourceTableRow, 'kind' | 'colorIndex'>;
    const colorFor = (row: TableColor) => palette[sourceTableColorKey(row)] || sourceTableColorVariable(row);
    const rowLabel = (row: EnergySourceTableRow) => row.suffix ? $_(`page.screen.energyUsage.${row.suffix}`, { values: { name: row.label } }) : row.label;
    const totalLabel = (type: string) => $_(`page.screen.energySourceTotals.${type}`);
    const energyLabel = (row: { value: number; unit: string; displayPrecision?: number }) => formatEnergy(row.value, row.unit, $locale ?? undefined, row.displayPrecision);
    const costLabel = (cost: number | null) => cost === null || !data.currency ? '' : new Intl.NumberFormat($locale ?? undefined, { style: 'currency', currency: data.currency }).format(cost);

    function observePalette(node: HTMLTableElement, currentGroups: EnergySourceTableGroup[]) {
        const read = () => { palette = resolveSourcesTableColors(getComputedStyle(node), currentGroups, document.documentElement.dataset.screenTheme !== 'light'); };
        read();
        const observer = new MutationObserver(read);
        observer.observe(document.documentElement, { attributes: true, attributeFilter: ['data-screen-theme'] });
        return { update(next: EnergySourceTableGroup[]) { currentGroups = next; read(); }, destroy() { observer.disconnect(); } };
    }
</script>
{#snippet sourceMarker(row: TableColor)}<span class="source-marker" style:--source-color={colorFor(row)}></span>{/snippet}
<div class="table-viewport" class:compact class:portrait>
<table class="energy-sources-table" class:compact class:portrait class:empty={!groups.length} class:has-cost={showCosts} use:observePalette={groups}>
    <colgroup><col class="marker-column" /><col class="source-column" /><col class="value-column" />{#if showCosts}<col class="cost-column" />{/if}</colgroup>
    <thead><tr><th aria-hidden="true"></th><th scope="col"><span class="cell-text" title={$_('page.screen.energySource')}>{$_('page.screen.energySource')}</span></th><th scope="col" class="numeric"><span class="cell-text" title={$_('page.screen.energyAmount')}>{$_('page.screen.energyAmount')}</span></th>{#if showCosts}<th scope="col" class="numeric"><span class="cell-text" title={$_('page.screen.energyCost')}>{$_('page.screen.energyCost')}</span></th>{/if}</tr></thead>
    <tbody>
        {#each groups as group (group.type)}
            {#if !totalsOnly || group.type === 'home'}{#each group.rows as row (row.key)}<tr><td class="marker-cell" aria-hidden="true">{@render sourceMarker(row)}</td><th scope="row"><span class="cell-text" title={rowLabel(row)}>{rowLabel(row)}</span></th><td class="numeric"><span class="cell-text" title={energyLabel(row)}>{energyLabel(row)}</span></td>{#if showCosts}<td class="numeric"><span class="cell-text" title={costLabel(row.cost)}>{costLabel(row.cost)}</span></td>{/if}</tr>{/each}{/if}
            {#each group.totals as total (total.unit)}<tr class:source-total={!totalsOnly}><td class="marker-cell" aria-hidden="true">{#if totalsOnly}{@render sourceMarker(total)}{/if}</td><th scope="row"><span class="cell-text" title={totalLabel(group.type)}>{totalLabel(group.type)}</span></th><td class="numeric"><span class="cell-text" title={energyLabel(total)}>{energyLabel(total)}</span></td>{#if showCosts}<td class="numeric"><span class="cell-text" title={costLabel(total.cost)}>{costLabel(total.cost)}</span></td>{/if}</tr>{/each}
        {/each}
    </tbody>
</table>
</div>
<style>
    .table-viewport { width:100%; min-width:0; overflow-x:auto; }
    .energy-sources-table { --marker-column-width:3rem; --value-column-width:8.5rem; width:100%; table-layout:fixed; border-collapse:collapse; font-size:0.875rem; line-height:1.4; color:var(--screen-text-primary); }
    .marker-column { width:var(--marker-column-width); }
    .value-column { width:var(--value-column-width); }
    .cost-column { width:var(--cost-column-width); }
    .has-cost { --value-column-width:clamp(5.5rem, 30%, 9rem); --cost-column-width:clamp(5rem, 28%, 8.5rem); }
    th,td { height:3.25rem; padding:0.75rem 1rem; border-bottom:1px solid var(--screen-tile-border); font-weight:400; vertical-align:middle; }
    th { text-align:left; }
    thead th { height:3.5rem; font-weight:500; }
    .energy-sources-table.empty thead th { border-bottom:0; }
    .numeric { text-align:right; white-space:nowrap; }
    .cell-text { display:block; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
    .marker-cell { padding-inline-end:0; }
    .source-marker { display:block; box-sizing:border-box; width:2rem; height:1rem; border:1px solid var(--source-color); border-radius:0.2rem; background:color-mix(in srgb, var(--source-color) 50%, transparent); }
    .source-total th,.source-total td { font-weight:500; border-top:1px solid var(--screen-tile-border); }
    tbody tr:last-child th,tbody tr:last-child td { border-bottom:0; }
    .compact { --marker-column-width:2.01rem; --value-column-width:2.68rem; --source-column-min-width:4.1875rem; min-width:calc(var(--marker-column-width) + var(--source-column-min-width) + var(--value-column-width)); font-size:0.58rem; }
    .compact.has-cost { --cost-column-width:2.68rem; min-width:calc(var(--marker-column-width) + var(--source-column-min-width) + var(--value-column-width) + var(--cost-column-width)); }
    .compact { table-layout:auto; }
    .compact th,.compact td { height:auto; padding:0.625rem 0.67rem; }
    .compact th[scope="row"], .compact th[scope="col"]:not(.numeric) { max-width:0; }
    .compact .numeric .cell-text { overflow:visible; text-overflow:clip; }
    .compact .marker-cell { padding-inline-end:0; }
    .compact .source-marker { width:0.75rem; height:0.4375rem; border-radius:0.15rem; }
    .compact.portrait { --marker-column-width:1.25rem; --value-column-width:4.5rem; min-width:0; table-layout:fixed; }
    .compact.portrait.has-cost { --value-column-width:3.75rem; --cost-column-width:3.25rem; min-width:0; }
    .compact.portrait th,.compact.portrait td { padding-inline:0.25rem; }
    .compact.portrait .marker-cell { padding-inline-end:0; }
    .compact.portrait .numeric .cell-text { overflow:hidden; text-overflow:ellipsis; }
</style>
