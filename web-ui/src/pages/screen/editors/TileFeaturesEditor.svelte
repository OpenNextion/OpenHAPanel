<script lang="ts">
    import { _ } from 'svelte-i18n';
    import { dragHandle, dragHandleZone, SHADOW_ITEM_MARKER_PROPERTY_NAME, type DndEvent, type Item as DndItem } from 'svelte-dnd-action';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import DropDown from '@/component/Dropdown/DropDown.svelte';
    import { getEditableTileFeatureDefinitions } from '@/constant/tileFeatureRules';
    import { getTileFeaturePosition, type TTileFeaturePosition } from '@/constant/tileFeaturePosition';
    import { haRegistryStore } from '@/stores/haRegistry';
    import type { IHassScreenConfigCard, IHassScreenConfigFeature } from '@/types/screenConfig';
    let { value, onchange }: { value: IHassScreenConfigCard['data']; onchange: (value: IHassScreenConfigCard['data']) => void } = $props();
    type TFeatureItem = DndItem & { id: string; value: IHassScreenConfigFeature };
    let featureDndItems = $state<TFeatureItem[] | null>(null);
    let featureToAdd = $state('');
    const entityId = $derived(value.entity ?? '');
    const selectedFeatures = $derived(value.features ?? []);
    const featuresPosition = $derived(getTileFeaturePosition(value.features_position));
    const availableFeatureEditors = $derived(getEditableTileFeatureDefinitions(entityId, $haRegistryStore.statesById.get(entityId)));
    const availableFeatureOptions = $derived(availableFeatureEditors.filter((feature) => !selectedFeatures.some((selected) => selected.type === feature.type)).map((feature) => ({ label: $_(feature.labelKey), value: feature.type })));
    const featureItems: TFeatureItem[] = $derived(featureDndItems ?? selectedFeatures.map((feature) => ({ id: feature.type, value: feature })));
    function handleFeatureConsider(event: CustomEvent<DndEvent<TFeatureItem>>) { featureDndItems = event.detail.items; }
    function handleFeatureFinalize(event: CustomEvent<DndEvent<TFeatureItem>>) {
        onchange({ ...value, features: event.detail.items.filter((item) => !item[SHADOW_ITEM_MARKER_PROPERTY_NAME]).map((item) => item.value) });
        featureDndItems = null;
    }
    function addFeature(type: string) {
        if (!type || selectedFeatures.some((feature) => feature.type === type)) return;
        onchange({ ...value, features: [...selectedFeatures, { type, data: {} }] });
        featureDndItems = null; featureToAdd = '';
    }
    function removeFeature(type: string) {
        const features = selectedFeatures.filter((feature) => feature.type !== type);
        onchange({ ...value, features, ...(!features.length ? { features_position: 'bottom' } : {}) });
        featureDndItems = null;
    }
    function setFeaturesPosition(position: TTileFeaturePosition) {
        onchange({ ...value, features_position: position, ...(position === 'inline' ? { full_width: true } : {}) });
    }
</script>
<details class="entity-config-section" class:entity-config-disabled={!entityId} inert={!entityId} open>
    <summary
        ><span class="section-leading-icon"><SvgIcon name="features.svg" /></span><span>{$_('page.screen.features')}</span><span class="section-chevron"
            ><SvgIcon name="arrowRight.svg" /></span
        ></summary
    >
    <fieldset class="feature-editors" disabled={!entityId} inert={!entityId}>
    {#if !entityId || !availableFeatureEditors.length}
        <div class="feature-placeholder" role="status">
            <SvgIcon name="mdi:alert-circle-outline" />
            <span>{$_('page.screen.comingSoon')}</span>
        </div>
    {:else}
        {#if selectedFeatures.length}
            <div
                class="selected-feature-list"
                role="list"
                aria-label={$_('page.screen.features')}
                use:dragHandleZone={{ items: featureItems, type: 'entity-features', dropFromOthersDisabled: true, morphDisabled: true, dropTargetStyle: { outline: 'none' }, delayTouchStart: 250 }}
                onconsider={handleFeatureConsider}
                onfinalize={handleFeatureFinalize}
            >
                {#each featureItems as item (`${item.id}-${item[SHADOW_ITEM_MARKER_PROPERTY_NAME] ? 'shadow' : 'item'}`)}
                    {@const feature = availableFeatureEditors.find((entry) => entry.type === item.value.type)}
                    {#if feature}
                        <div class="selected-feature-row" role="listitem">
                            <span use:dragHandle class="feature-drag-handle" aria-hidden="true"><SvgIcon name="mdi:drag-horizontal-variant" /></span>
                            <span class="selected-feature-label">{$_(feature.labelKey)}</span>
                        <button class="remove-feature-button" type="button" aria-label={`${$_('page.screen.deleteEntity')}: ${$_(feature.labelKey)}`} onclick={() => removeFeature(feature.type)}><SvgIcon name="mdi:delete" /></button>
                        </div>
                    {/if}
                {/each}
            </div>
        {/if}
        <div class="add-feature-dropdown">
            <DropDown
                id="entity-settings-add-feature"
                bind:value={featureToAdd}
                options={availableFeatureOptions}
                disabled={!availableFeatureOptions.length}
                ariaLabel={$_('page.screen.addFeature')}
                onchange={addFeature}
            >
                <span class="add-feature-trigger"><SvgIcon name="mdi:plus" /><span>{$_('page.screen.addFeature')}</span></span>
            </DropDown>
        </div>
    {/if}
    {#if selectedFeatures.length}
        <fieldset class="features-position-setting">
            <legend>{$_('page.screen.featuresPosition')}</legend>
            <div class="features-position-options">
                <label class:active={featuresPosition === 'bottom'} class="features-position-option">
                    <span class="features-position-radio">
                        <input type="radio" name="features-position" value="bottom" checked={featuresPosition === 'bottom'} onchange={() => setFeaturesPosition('bottom')} />
                        <span class="features-position-radio-icon" aria-hidden="true"><SvgIcon name="mdi:circle" size="12px" /></span>
                    </span>
                    <span class="features-position-copy"><strong>{$_('page.screen.featuresPositionBottom')}</strong><small>{$_('page.screen.featuresPositionBottomHint')}</small></span>
                    <svg class="features-position-example" viewBox="0 0 96 48" aria-hidden="true" focusable="false">
                        <rect class="example-frame" x="1" y="1" width="94" height="46" rx="7" />
                        <rect class="example-block" x="9" y="8" width="78" height="12" rx="2" />
                        <rect class="example-block secondary" x="9" y="28" width="78" height="12" rx="2" />
                    </svg>
                </label>
                <label class:active={featuresPosition === 'inline'} class="features-position-option">
                    <span class="features-position-radio">
                        <input type="radio" name="features-position" value="inline" checked={featuresPosition === 'inline'} onchange={() => setFeaturesPosition('inline')} />
                        <span class="features-position-radio-icon" aria-hidden="true"><SvgIcon name="mdi:circle" size="12px" /></span>
                    </span>
                    <span class="features-position-copy"><strong>{$_('page.screen.featuresPositionInline')}</strong><small>{$_('page.screen.featuresPositionInlineHint')}</small></span>
                    <svg class="features-position-example features-position-example-inline" viewBox="0 0 96 30" aria-hidden="true" focusable="false">
                        <rect class="example-frame" x="1" y="1" width="94" height="28" rx="7" />
                        <rect class="example-block" x="9" y="9" width="36" height="12" rx="2" />
                        <rect class="example-block secondary" x="51" y="9" width="36" height="12" rx="2" />
                    </svg>
                </label>
            </div>
        </fieldset>
    {/if}
    </fieldset>
</details>
<style lang="scss">
    @use './editorSections';
    @use './tileFeaturesEditor';
</style>
