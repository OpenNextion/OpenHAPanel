<script lang="ts">
    import { _ } from 'svelte-i18n';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import DropDown from '@/component/Dropdown/DropDown.svelte';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { getScreenActionOptions, type TActionSelection, type TEntityPickerMode } from '@/hooks/useScreenConfiguration';
    import { haRegistryStore } from '@/stores/haRegistry';
    import type { IHassScreenActionConfig } from '@/types/screenConfig';
    import { toActionSelection, updateTileInteraction } from './tileEditorModel';
    let { entityId, mode, value, onchange }: { entityId: string; mode: TEntityPickerMode; value?: IHassScreenActionConfig; onchange: (value: IHassScreenActionConfig) => void } = $props();
    const entity = $derived(getHassEntityPresentation(entityId, $haRegistryStore, { variant: mode }));
    const interactions = $derived(mode === 'badge' ? entity.config?.badgeInteractions ?? entity.interactions : entity.interactions);
    const tapOptions = $derived(getScreenActionOptions(interactions.tap, $_));
    const holdOptions = $derived(getScreenActionOptions(interactions.hold, $_));
    const iconTapOptions = $derived(getScreenActionOptions(entity.interactions.iconTap, $_));
    const tap = $derived(toActionSelection(value?.tap_action));
    const hold = $derived(toActionSelection(value?.hold_action));
    const iconTap = $derived(toActionSelection(value?.icon_tap_action));
    const label = (options: { value: string; label: string }[], value: string) => options.find((option) => option.value === value)?.label ?? value;
    const select = (key: keyof IHassScreenActionConfig, selection: string | number) => onchange(updateTileInteraction(value, key, selection as TActionSelection));
</script>
<details class="entity-config-section" class:entity-config-disabled={!entityId} inert={!entityId} open>
    <summary><span class="section-leading-icon"><SvgIcon name="interactions.svg" /></span><span>{$_('page.screen.interactions')}</span><span class="section-chevron"><SvgIcon name="arrowRight.svg" /></span></summary>
    <fieldset class="interaction-fields" disabled={!entityId}>
        <div class="behavior-field"><span>{$_('page.screen.tapBehavior')}</span><DropDown value={tap} options={tapOptions} ariaLabel={$_('page.screen.tapBehavior')} onchange={(value) => select('tap_action', value)}><span>{label(tapOptions, tap)}</span></DropDown></div>
        {#if mode === 'entity'}<div class="behavior-field"><span>{$_('page.screen.iconTapBehavior')}</span><DropDown value={iconTap} options={iconTapOptions} ariaLabel={$_('page.screen.iconTapBehavior')} onchange={(value) => select('icon_tap_action', value)}><span>{label(iconTapOptions, iconTap)}</span></DropDown></div>{/if}
        {#if interactions.hold.supported}<div class="behavior-field"><span>{$_('page.screen.longPressBehavior')}</span><DropDown value={hold} options={holdOptions} ariaLabel={$_('page.screen.longPressBehavior')} onchange={(value) => select('hold_action', value)}><span>{label(holdOptions, hold)}</span></DropDown></div>{/if}
    </fieldset>
</details>
<style lang="scss">
    @use './editorSections';
    @use './interactionsEditor';
</style>
