<script lang="ts">
    import { _ } from 'svelte-i18n';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import { getEnergyCollection } from '@/stores/energyCollection';
    import ConfigurationErrorCard from '@/component/ConfigurationErrorCard.svelte';
    import EnergyDatePickerCard from '@/component/EnergyCard/EnergyDatePickerCard.svelte';
    import EnergyDistributionCard from '@/component/EnergyCard/EnergyDistributionCard.svelte';
    import EnergyUsageGraphCard from '@/component/EnergyCard/EnergyUsageGraphCard.svelte';
    import EnergyCardHeader from '@/component/EnergyCard/EnergyCardHeader.svelte';
    import EnergySourcesTableCard from '@/component/EnergyCard/EnergySourcesTableCard.svelte';
    import { buildEnergyUsageModel } from '@/services/energyUsageModel';
    import { gridEnergyCost, hasEnergyCosts } from '@/services/energyCosts';
    import { readable } from 'svelte/store';
    import type { EnergyCollectionState } from '@/stores/energyCollection';
    import { isEnergyCollectionKeyValid } from '@/utils/energyCollectionKey';
    let { card, compact = false }: { card: IHassScreenConfigCard; compact?: boolean } = $props();
    const title = $derived(String(card.data.title ?? ''));
    const key = $derived(String(card.data.collection_key ?? ''));
    const valid = $derived(isEnergyCollectionKeyValid(key));
    const collection = $derived(valid ? getEnergyCollection(key, card.type === 'energy-date-selection', card.type === 'energy-usage-graph') : undefined);
    const energyState = $derived(collection?.state ?? readable<EnergyCollectionState>({ loading: false }));
    const usageSummary = $derived.by(() => {
        const data = $energyState.data;
        if (!data || card.type !== 'energy-usage-graph') return undefined;
        const total = buildEnergyUsageModel(data).buckets.reduce((sum, bucket) => sum + bucket.usedTotal, 0);
        const hasCost = hasEnergyCosts(data.sources, ['grid']);
        return { total, cost: hasCost ? gridEnergyCost(data) ?? undefined : undefined, currency: data.currency };
    });
</script>
<div class="energy-card-preview" class:compact class:has-title={Boolean(title)} class:date-picker={valid && card.type === 'energy-date-selection'} class:sources-table={valid && card.type === 'energy-sources-table'} class:usage-graph={valid && card.type === 'energy-usage-graph'} class:distribution={valid && card.type === 'energy-distribution'} class:unconfigured-distribution={valid && card.type === 'energy-distribution' && !$energyState.error && $energyState.data?.configured === false}>
    {#if !valid}<ConfigurationErrorCard message={$_('page.screen.collectionKeyError')} />
    {:else}
        {#if title && card.type !== 'energy-date-selection'}
            <div class="energy-heading"><EnergyCardHeader {title} total={usageSummary?.total} cost={usageSummary?.cost} currency={usageSummary?.currency} {compact} /></div>
        {/if}
        {#if $energyState.error}
            <div class="energy-status" role="status"><span>{$_('page.screen.energyLoadFailed')}</span><button type="button" onclick={(event) => { event.stopPropagation(); collection?.refresh(); }}>{$_('page.screen.retryEnergy')}</button></div>
        {:else if !$energyState.data}<div class="energy-status" role="status">{$_('page.screen.loadingEnergy')}</div>
        {:else if card.type === 'energy-date-selection'}<EnergyDatePickerCard data={$energyState.data} />
        {:else if card.type === 'energy-distribution'}<EnergyDistributionCard data={$energyState.data} hasTitle={Boolean(title)} />
        {:else if card.type === 'energy-usage-graph'}<EnergyUsageGraphCard data={$energyState.data} {compact} />
        {:else if card.type === 'energy-sources-table'}<EnergySourcesTableCard data={$energyState.data} types={card.data.types} totalsOnly={card.data.show_only_totals} {compact} />{/if}
    {/if}
</div>
<style>
    .energy-card-preview { display:flex; width:100%; min-width:0; padding:0.75rem; flex-direction:column; border:1px solid var(--screen-tile-border); border-radius:var(--screen-card-border-radius); background:var(--screen-tile-background); color:var(--screen-text-primary); }
    .compact { padding:0.5rem; }
    .energy-heading { display:flex; min-width:0; align-items:center; }
    .compact .energy-heading { box-sizing:border-box; height:2.05rem; padding-inline:0.67rem; flex:0 0 auto; }
    .energy-card-preview.usage-graph:not(.compact) .energy-heading { margin-bottom:0.5rem; }
    .energy-card-preview.usage-graph { padding-inline:0.5rem; }
    .energy-card-preview.usage-graph.compact { padding:0.375rem 0; }
    .energy-card-preview.usage-graph.compact .energy-heading { margin-top:-0.375rem; }
    .date-picker { padding:0; border:0; }
    .energy-card-preview.sources-table { padding:0; overflow:hidden; }
    .energy-card-preview.distribution.compact { padding:0; overflow:hidden; }
    .energy-card-preview.distribution.unconfigured-distribution { padding:0; overflow:hidden; }
    .unconfigured-distribution:not(.compact) .energy-heading { padding:0.75rem; }
    .energy-card-preview.distribution.has-title { padding-top:0; }
    .distribution .energy-heading { padding-block:0.75rem; }
    .distribution.compact .energy-heading { height:auto; padding-block:0.67rem; }
    .energy-status { display:flex; min-height:5rem; align-items:center; justify-content:center; flex-direction:column; gap:0.75rem; color:var(--screen-text-secondary); font-size:0.8rem; }
    button { border:1px solid var(--screen-tile-border); border-radius:0.5rem; background:transparent; color:var(--screen-text-primary); }
</style>
