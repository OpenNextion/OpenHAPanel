<script lang="ts">
    import { _ } from 'svelte-i18n';
    import ConfigurationErrorCard from '@/component/ConfigurationErrorCard.svelte';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import HassEntityRow from '@/component/HassEntityRow/HassEntityRow.svelte';
    import StatisticsGraphCard from '@/component/StatisticsGraph/StatisticsGraphCard.svelte';
    import EnergyCardPreview from '@/component/EnergyCardPreview.svelte';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { getRenderableTileFeatures } from '@/constant/tileFeatureRules';
    import { getTileFeaturePosition } from '@/constant/tileFeaturePosition';
    import { haRegistryStore } from '@/stores/haRegistry';
    import { shouldShowScreenEntityIconBackground } from '@/stores/screenConfig';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import type { TEntityPickerMode } from '@/hooks/useScreenConfiguration';
    let { card, mode }: { card: IHassScreenConfigCard; mode: TEntityPickerMode } = $props();
    const isTile = $derived(mode === 'badge' || card.type === 'tile');
    const isEmptyStatisticsCard = $derived(mode === 'entity' && card.type === 'statistics-graph' && !card.data.entities?.length);
    const entityId = $derived(card.data.entity ?? '');
    const entity = $derived(getHassEntityPresentation(entityId, $haRegistryStore, { variant: mode }));
    const features = $derived(mode === 'entity' ? getRenderableTileFeatures(entityId, entity.stateObject, card.data.features ?? []) : []);
    const position = $derived(getTileFeaturePosition(card.data.features_position));
    const fullWidth = $derived(card.data.full_width !== false);
</script>
<div class="preview-surface" class:badge-preview={mode === 'badge'} class:entity-preview={mode === 'entity' && isTile && Boolean(entityId)} class:full-width-preview={mode === 'entity' && isTile && fullWidth} class:inline-preview={mode === 'entity' && isTile && features.length > 0 && position === 'inline'}>
    {#if isEmptyStatisticsCard}<ConfigurationErrorCard framed message={$_('page.screen.statisticEntityRequired')} />
    {:else if card.type === 'statistics-graph'}<StatisticsGraphCard {card} />
    {:else if card.type.startsWith('energy-')}<EnergyCardPreview {card} />
    {:else if !entityId}<ConfigurationErrorCard framed message={$_(mode === 'entity' && card.type === 'tile' ? 'page.screen.tileEntityRequired' : 'page.screen.statisticEntityRequired')} />
    {:else if entity.supported}<HassEntityRow variant={mode} {entityId} showIconBackground={shouldShowScreenEntityIconBackground(entityId, card.data.actionConfig)} {features} featuresPosition={position} fullWidth={mode === 'entity' && fullWidth} />
    {:else}<span class="unavailable-preview"><SvgIcon name={entity.icon} />{$_('hassEntityState.unavailable')}</span>{/if}
</div>
<style lang="scss">
    @use './cardEditorPreview';
</style>
