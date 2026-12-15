<script lang="ts">
    import { _ } from 'svelte-i18n';
    import SearchInput from '@/component/Input/SearchInput.svelte';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import EnergyDatePickerArrows from '@/component/EnergyCard/EnergyDatePickerArrows.svelte';
    import HassEntityRow from '@/component/HassEntityRow/HassEntityRow.svelte';
    import { haRegistryStore, haRegistryTreeStore } from '@/stores/haRegistry';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { searchScreenEntities } from '@/hooks/useScreenConfiguration';
    import { SCREEN_CARD_CATALOG } from './cardCatalog';
    import { formatEnergyDate } from '@/utils/energyDate';

    let { onselect }: { onselect: (type: string, entityId?: string) => void } = $props();
    let query = $state('');
    let expandedGroups = $state<Record<string, boolean>>(Object.fromEntries(SCREEN_CARD_CATALOG.map((group) => [group.id, true])));
    $effect(() => {
        void query;
        expandedGroups = Object.fromEntries(SCREEN_CARD_CATALOG.map((group) => [group.id, true]));
    });
    const groups = $derived.by(() => {
        const terms = query.trim().toLocaleLowerCase().split(/\s+/).filter(Boolean);
        return SCREEN_CARD_CATALOG.map((group) => ({ ...group, cards: group.cards.filter((card) => {
            const text = `${$_(group.labelKey)} ${$_(card.labelKey)} ${$_(card.descriptionKey)} ${card.type}`.toLocaleLowerCase();
            return terms.every((term) => text.includes(term));
        }) })).filter((group) => group.cards.length);
    });
    const previewEntityId = $derived.by(() => {
        void $haRegistryTreeStore;
        return searchScreenEntities('').find(({ entity }) => getHassEntityPresentation(entity.id, $haRegistryStore).supported)?.entity.id;
    });
    const today = formatEnergyDate(new Date());
</script>

<div class="card-catalog">
    <SearchInput bind:value={query} placeholder={$_('page.screen.searchCards')} />
    <div class="card-catalog-groups">
        {#each groups as group (group.id)}
            <details class="card-catalog-group" bind:open={expandedGroups[group.id]}>
                <summary><span>{$_(group.labelKey)}</span><SvgIcon name="arrowRight.svg" /></summary>
                <div class="card-catalog-grid">
                    {#each group.cards as card (card.type)}
                        <button class="catalog-card" type="button" onclick={() => onselect(card.type, card.type === 'tile' ? previewEntityId : undefined)}>
                            <strong>{$_(card.labelKey)}</strong>
                            {#if card.type === 'tile' && previewEntityId}
                                <div class="catalog-card-preview"><HassEntityRow entityId={previewEntityId} fullWidth /></div>
                            {:else if card.type === 'energy-date-selection'}
                                <div class="catalog-date-preview"><SvgIcon name="mdi:calendar" /><span class="catalog-date-label">{today}</span><EnergyDatePickerArrows /></div>
                            {:else}
                                <span class="catalog-card-description">{$_(card.descriptionKey)}</span>
                            {/if}
                        </button>
                    {/each}
                </div>
            </details>
        {:else}
            <div class="catalog-empty" role="status">{$_('page.screen.noCardMatchesSearch')}</div>
        {/each}
    </div>
</div>

<style lang="scss">
    .card-catalog { display:flex; min-width:0; min-height:0; padding:0.875rem 0.75rem; flex:1 1 auto; flex-direction:column; gap:0.75rem; overflow-y:auto; }
    .card-catalog > :global(.search-input) { flex:0 0 auto; }
    .card-catalog-groups { display:flex; min-width:0; flex-direction:column; gap:1.5rem; }
    .card-catalog-group { min-width:0; }
    summary { display:flex; min-height:2rem; padding:0.375rem 0; align-items:center; justify-content:space-between; gap:0.5rem; color:var(--picker-text); font-size:0.875rem; font-weight:500; cursor:pointer; list-style:none; }
    summary::-webkit-details-marker { display:none; }
    summary > :global(.sf-icon) { font-size:0.75rem; transform:rotate(90deg); }
    details[open] > summary > :global(.sf-icon) { transform:rotate(-90deg); }
    .card-catalog-grid { display:grid; min-width:0; padding-top:0.5rem; grid-template-columns:repeat(3,minmax(0,1fr)); gap:0.75rem; }
    .catalog-card { display:flex; min-width:0; min-height:9.25rem; padding:0.75rem; flex-direction:column; gap:1rem; border:1px solid var(--picker-border); border-radius:0.75rem; background:var(--selected-preview-bg); color:var(--picker-text); font:inherit; font-size:0.875rem; text-align:center; cursor:pointer; }
    .catalog-card:hover { border-color:var(--primary-button-bg); }
    .catalog-card:focus-visible { outline:2px solid var(--primary-button-bg); outline-offset:2px; }
    .catalog-card strong { font-weight:500; }
    .catalog-card-description { display:grid; min-width:0; flex:1; place-items:center; font-size:0.8rem; line-height:1.4; }
    .catalog-card-preview { display:flex; min-width:0; width:100%; margin-block:auto; text-align:left; }
    .catalog-card-preview :global(.hass-entity-row) { width:100%; pointer-events:none; }
    .catalog-date-preview { display:flex; min-height:3.5rem; margin-block:auto; padding:0.75rem; align-items:center; gap:0.5rem; border:1px solid var(--screen-tile-border); border-radius:0.75rem; background:var(--screen-tile-background); color:var(--screen-text-primary); text-align:left; }
    .catalog-date-label { min-width:0; flex:1; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
    .catalog-empty { padding:2rem 1rem; color:var(--picker-muted); text-align:center; }
    @media (max-width:43.75rem) { .card-catalog-grid { grid-template-columns:repeat(2,minmax(0,1fr)); } }
    @media (max-width:26rem) { .card-catalog-grid { grid-template-columns:minmax(0,1fr); } }
</style>
