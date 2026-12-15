<script lang="ts">
    import { _ } from 'svelte-i18n';
    import EntitySearchDropdown from '@/component/EntitySearchDropdown/EntitySearchDropdown.svelte';
    import SettingSwitch from '@/component/SettingSwitch/SettingSwitch.svelte';
    import EntityInteractionsEditor from './EntityInteractionsEditor.svelte';
    import TileFeaturesEditor from './TileFeaturesEditor.svelte';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { searchScreenEntities, type TEntityPickerMode } from '@/hooks/useScreenConfiguration';
    import { getTileFeaturePosition } from '@/constant/tileFeaturePosition';
    import { haRegistryStore } from '@/stores/haRegistry';
    import { EMessageType, sendMessage } from '@/stores/message';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import { changeTileEntity } from './tileEditorModel';
    let { value, mode, tab, onchange }: { value: IHassScreenConfigCard['data']; mode: TEntityPickerMode; tab: 'config' | 'layout'; onchange: (value: IHassScreenConfigCard['data']) => void } = $props();
    let selectedEntityId = $state('');
    const entityId = $derived(value.entity ?? '');
    const inline = $derived(getTileFeaturePosition(value.features_position) === 'inline');
    $effect(() => { selectedEntityId = entityId; });
    function selectEntity(next: string) {
        if (next && !searchScreenEntities('').some((result) => result.entity.id === next)) { selectedEntityId = entityId; return; }
        if (next && !getHassEntityPresentation(next, $haRegistryStore).supported) {
            selectedEntityId = entityId;
            sendMessage(EMessageType.ERROR, $_('page.screen.entityNotSupported'));
            return;
        }
        onchange(changeTileEntity(value, next));
    }
</script>
{#if mode === 'badge' || tab === 'config'}
    <section class="configured-entity">
        <span>{$_('page.screen.entity')}</span>
        <EntitySearchDropdown id="entity-settings-entity" bind:value={selectedEntityId} emptyLabel={$_('page.screen.searchEntity')} showClearIcon={false} variant={mode} ariaLabel={$_('page.screen.searchEntity')} searchPlaceholder={$_('page.screen.searchEntity')} noOptionsText={$_('page.screen.noEntities')} onchange={selectEntity} />
    </section>
    <EntityInteractionsEditor {entityId} {mode} value={value.actionConfig} onchange={(actionConfig) => onchange({ ...value, actionConfig })} />
    {#if mode === 'entity'}{#key entityId}<TileFeaturesEditor {value} {onchange} />{/key}{/if}
{:else}
    <section class="layout-settings">
        <div class="layout-setting-copy"><strong>{$_('page.screen.fullWidth')}</strong><p>{$_('page.screen.fullWidthHint')}</p></div>
        <SettingSwitch checked={Boolean(value.full_width)} disabled={inline} ariaLabel={$_('page.screen.fullWidth')} onchange={(event) => { if (!inline) onchange({ ...value, full_width: event.currentTarget.checked }); }} />
    </section>
{/if}
<style lang="scss">
    @use './tileCardEditor';
</style>
