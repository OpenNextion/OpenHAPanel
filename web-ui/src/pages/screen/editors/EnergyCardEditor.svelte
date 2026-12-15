<script lang="ts">
    import { _ } from 'svelte-i18n';
    import CardTitleField from '@/component/CardFields/CardTitleField.svelte';
    import EnergyCollectionKeyField from '@/component/CardFields/EnergyCollectionKeyField.svelte';
    import HaCheckboxGroup from '@/component/HaForm/HaCheckboxGroup.svelte';
    import SettingSwitch from '@/component/SettingSwitch/SettingSwitch.svelte';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import { ENERGY_SOURCE_TYPES, getEnergyEditorFields } from './energyEditorModel';
    let { type, value, onchange }: { type: string; value: IHassScreenConfigCard['data']; onchange: (value: IHassScreenConfigCard['data']) => void } = $props();
    const fields = $derived(getEnergyEditorFields(type));
    const types = $derived(value.types ?? []);
    const sourceOptions = $derived(ENERGY_SOURCE_TYPES.map((type) => ({ value: type, label: $_(`page.screen.energyType.${type}`) })));
    const patch = (data: Partial<IHassScreenConfigCard['data']>) => onchange({ ...value, ...data });
</script>
<div class="card-config-fields">
    {#if fields.title}<CardTitleField value={value.title} onchange={(title) => patch({ title })} />{/if}
    {#if fields.sources}
        <div class="energy-source-options">
            <HaCheckboxGroup label={$_('page.screen.energyTypes')} options={sourceOptions} value={types} onchange={(types) => patch({ types })} />
            <div class="energy-totals-field"><span>{$_('page.screen.energyTotalsOnly')}</span><SettingSwitch checked={Boolean(value.show_only_totals)} ariaLabel={$_('page.screen.energyTotalsOnly')} onchange={(event) => patch({ show_only_totals: event.currentTarget.checked })} /></div>
        </div>
    {/if}
    <EnergyCollectionKeyField value={value.collection_key} onchange={(collection_key) => patch({ collection_key })} />
</div>
<style lang="scss">
    @use './cardEditorFields' as fields with ($statistics: false);
    .energy-source-options { display:grid; min-width:0; grid-template-columns:repeat(2,minmax(0,1fr)); align-items:start; gap:1rem; }
    .energy-totals-field { display:flex; min-width:0; min-height:1.625rem; align-items:center; justify-content:space-between; gap:0.5rem; color:var(--bs-body-color); font-size:0.875rem; }
    .energy-totals-field > span { min-width:0; }
    @media (max-width:43.75rem) { .energy-source-options { grid-template-columns:minmax(0,1fr); } }
</style>
