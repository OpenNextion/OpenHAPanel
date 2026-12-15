<script lang="ts">
    import { _ } from 'svelte-i18n';
    import { dndzone, SHADOW_ITEM_MARKER_PROPERTY_NAME, type DndEvent, type Item as DndItem } from 'svelte-dnd-action';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import HassEntityRow from '@/component/HassEntityRow/HassEntityRow.svelte';
    import StatisticsGraphCard from '@/component/StatisticsGraph/StatisticsGraphCard.svelte';
    import EnergyCardPreview from '@/component/EnergyCardPreview.svelte';
    import { getRenderableTileFeatures } from '@/constant/tileFeatureRules';
    import { getTileFeaturePosition } from '@/constant/tileFeaturePosition';
    import { haRegistryStore } from '@/stores/haRegistry';
    import { shouldShowScreenEntityIconBackground } from '@/stores/screenConfig';
    import type { IHassStateEntry } from '@/types/haRegistry';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import { prepareDraggedEntity } from './screenDragPreview';

    let {
        cards,
        editing,
        screenTitle,
        onAdd,
        onSettings,
        onReorder,
    }: {
        cards: IHassScreenConfigCard[];
        editing: boolean;
        screenTitle: string;
        onAdd: () => void;
        onSettings: (cardId: string) => void;
        onReorder: (cards: IHassScreenConfigCard[]) => void;
    } = $props();

    type TCardItem = DndItem & { id: string; value: IHassScreenConfigCard };
    let dndItems = $state<TCardItem[] | null>(null);
    const items: TCardItem[] = $derived(dndItems ?? cards.map((card, index) => ({ id: card.id ?? card.data.entity ?? `${card.type}-${index}`, value: card })));

    $effect(() => {
        if (!editing) dndItems = null;
    });

    function handleConsider(event: CustomEvent<DndEvent<TCardItem>>) {
        dndItems = event.detail.items;
    }

    function handleFinalize(event: CustomEvent<DndEvent<TCardItem>>) {
        onReorder(event.detail.items.filter((item) => !item[SHADOW_ITEM_MARKER_PROPERTY_NAME]).map((item) => item.value));
        dndItems = null;
    }

    function getEntityRowSpan(card: IHassScreenConfigCard, state: IHassStateEntry | undefined) {
        if (card.type !== 'tile' || !card.data.entity) return 1;
        const features = card.data.features ?? [];
        const renderedCount = getRenderableTileFeatures(card.data.entity, state, features).length;
        if (!renderedCount) return 1;
        return getTileFeaturePosition(card.data.features_position) === 'inline'
            ? Math.ceil((renderedCount + 1) / 2)
            : renderedCount + 1;
    }

</script>

{#if cards.length || editing}
    <div class="screen-entities-layout">
        {#if editing}
            <button class="add-entity-button" type="button" onclick={onAdd}>
                <SvgIcon name="mdi:plus" /> <span>{$_('page.screen.addEntity')}</span>
            </button>
        {/if}
        {#if cards.length}
            <div
                class="screen-entities"
                class:has-content-cards={cards.some((card) => card.type !== 'tile')}
                role="list"
                aria-label={$_('page.screen.entityList', { values: { name: screenTitle } })}
                use:dndzone={{
                    items,
                    type: 'screen-entities',
                    dragDisabled: !editing,
                    dropFromOthersDisabled: true,
                    dropTargetStyle: { outline: 'none' },
                    delayTouchStart: true,
                    centreDraggedOnCursor: true,
                    useCursorForDetection: true,
                    transformDraggedElement: prepareDraggedEntity,
                }}
                onconsider={handleConsider}
                onfinalize={handleFinalize}
            >
                {#each items as item (`${item.id}-${item[SHADOW_ITEM_MARKER_PROPERTY_NAME] ? 'shadow' : 'item'}`)}
                    {@const card = item.value}
                    {@const entityId = card.data.entity ?? ''}
                    {@const cardId = card.id ?? entityId}
                    {@const isTile = card.type === 'tile'}
                    {@const rowSpan = getEntityRowSpan(card, $haRegistryStore.statesById.get(entityId))}
                    <div
                        class:sortable-item={editing}
                        class:content-card={!isTile}
                        class:statistics-graph-preview-card={card.type === 'statistics-graph'}
                        class:energy-usage-graph-preview-card={card.type === 'energy-usage-graph'}
                        class:energy-sources-table-preview-card={card.type === 'energy-sources-table'}
                        class:full-width={!isTile || card.data.full_width !== false}
                        class:multi-row={rowSpan > 1}
                        class="screen-entity-sort-item"
                        style:--screen-entity-row-span={rowSpan}
                        role="listitem"
                    >
                        {#if isTile}
                            <HassEntityRow
                                entityId={entityId}
                                compactPreview
                                fullWidth={card.data.full_width}
                                showIconBackground={shouldShowScreenEntityIconBackground(entityId, card.data.actionConfig)}
                                features={card.data.features ?? []}
                                featuresPosition={getTileFeaturePosition(card.data.features_position)}
                                interactiveElement="div"
                                onclick={editing ? () => onSettings(cardId) : undefined}
                            />
                        {:else}
                            {#snippet contentCard()}
                                {#if card.type === 'statistics-graph'}<StatisticsGraphCard {card} compact />
                                {:else if card.type.startsWith('energy-')}<EnergyCardPreview {card} compact />{/if}
                            {/snippet}
                            {#if editing}
                                <div class="preview-card-button editing" role="button" tabindex="0" aria-label={card.data.title || card.type}
                                    onclick={() => onSettings(cardId)}
                                    onkeydown={(event) => { if (event.target === event.currentTarget && (event.key === 'Enter' || event.key === ' ')) { event.preventDefault(); onSettings(cardId); } }}>{@render contentCard()}</div>
                            {:else}<div class="preview-card-button">{@render contentCard()}</div>{/if}
                        {/if}
                    </div>
                {/each}
            </div>
        {/if}
    </div>
{/if}

<style lang="scss">
    .preview-card-button { display:block; width:100%; padding:0; border:0; border-radius:var(--screen-card-border-radius); background:transparent; color:inherit; text-align:left; cursor:default; }
    .preview-card-button.editing { cursor:pointer; }
</style>
