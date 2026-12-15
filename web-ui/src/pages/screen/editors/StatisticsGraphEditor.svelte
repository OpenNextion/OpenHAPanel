<script lang="ts">
    import { _ } from 'svelte-i18n';
    import CardTitleField from '@/component/CardFields/CardTitleField.svelte';
    import HaTextField from '@/component/HaForm/HaTextField.svelte';
    import HaRadioGroup from '@/component/HaForm/HaRadioGroup.svelte';
    import HaCheckboxGroup from '@/component/HaForm/HaCheckboxGroup.svelte';
    import HaSelect from '@/component/HaForm/HaSelect.svelte';
    import EntitySearchDropdown from '@/component/EntitySearchDropdown/EntitySearchDropdown.svelte';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { haRegistryStore } from '@/stores/haRegistry';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import type { THassStatisticsType } from '@/types/statistics';
    import { EMPTY_STATISTICS_METADATA, MAX_STATISTIC_ENTITIES, STATISTIC_PERIODS, STATISTIC_TYPES, addStatisticEntity, canSelectStatisticEntity, changeStatisticsPeriod, getAvailableStatisticTypes, getStatisticsRanges, getStatisticsUnits, hasExternalStatistic, isStatisticTypeEnabled, reconcileStatisticsDraft, removeStatisticEntity, replaceStatisticEntity, statisticEntityId, updateStatisticDetails } from './statisticsEditorModel';
    import { createStatisticsMetadataStore } from './statisticsMetadataStore';

    let { value, onchange }: { value: IHassScreenConfigCard['data']; onchange: (value: IHassScreenConfigCard['data']) => void } = $props();
    let editingStatistic = $state('');
    let activeYAxisField = $state<'min_y_axis' | 'max_y_axis'>('max_y_axis');
    let previousStatisticTypes: THassStatisticsType[] | undefined;
    const statisticMetadata = createStatisticsMetadataStore();
    const metadata = $derived($statisticMetadata.metadata ?? EMPTY_STATISTICS_METADATA);
    const entries = $derived(value.entities ?? []);
    const units = $derived(getStatisticsUnits(value, $haRegistryStore.statesById, metadata));
    const unitOptions = $derived(units.map((unit) => ({ value: unit, label: unit })));
    const ranges = $derived(getStatisticsRanges(value.period));
    const rangeOptions = $derived(ranges.map((range) => ({ value: range, label: $_(`page.screen.statisticsTimeRange.${range}`) })));
    const types = $derived(value.stat_types ?? []);
    const invalidYAxisRange = $derived(
        typeof value.min_y_axis === 'number' && Number.isFinite(value.min_y_axis)
        && typeof value.max_y_axis === 'number' && Number.isFinite(value.max_y_axis)
        && value.max_y_axis < value.min_y_axis,
    );
    const chartOptions = $derived([
        { value: 'line' as const, label: $_('page.screen.lineChart') },
        { value: 'bar' as const, label: $_('page.screen.barChart') },
    ]);
    const periodOptions = $derived(STATISTIC_PERIODS.map(([period, label]) => ({ value: period, label, disabled: period === '5minute' && hasExternalStatistic(value) })));
    const statisticOptions = $derived(STATISTIC_TYPES.map((type) => ({ value: type, label: $_(`page.screen.statType.${type}`), disabled: !isStatisticTypeEnabled(type, value, metadata) })));
    const patch = (data: Partial<IHassScreenConfigCard['data']>) => onchange({ ...value, ...data });

    function updateYAxis(field: 'min_y_axis' | 'max_y_axis', input: HTMLInputElement) {
        activeYAxisField = field;
        patch({ [field]: input.value === '' ? undefined : input.valueAsNumber });
    }

    function removeEntity(id: string) {
        const next = removeStatisticEntity(value, id, $haRegistryStore.statesById, $statisticMetadata.metadata);
        if (entries.length && !next.entities?.length) {
            previousStatisticTypes = getAvailableStatisticTypes(value, metadata, $haRegistryStore.statesById);
        }
        onchange(next);
        if (editingStatistic === id) editingStatistic = '';
    }

    $effect(() => {
        if (!$statisticMetadata.metadata) return;
        const next = reconcileStatisticsDraft(value, $haRegistryStore.statesById, metadata);
        if (JSON.stringify(next) !== JSON.stringify(value)) onchange(next);
    });
</script>

<div class="card-config-fields">
    <CardTitleField value={value.title} onchange={(title) => patch({ title })} />
    <div class="statistics-ha-grid statistics-primary-grid">
        <div class="statistics-chart-type"><HaRadioGroup label={$_('page.screen.chartType')} options={chartOptions} value={value.chart_type} onchange={(chart_type) => patch({ chart_type })} /></div>
        <div class="statistics-period"><HaRadioGroup label={$_('page.screen.statisticsPeriod')} options={periodOptions} value={value.period} onchange={(period) => onchange(changeStatisticsPeriod(value, period))} /></div>
        <div class="statistics-time-range"><HaSelect label={$_('page.screen.timeRange')} options={rangeOptions} value={value.time_range} searchable={false} onchange={(time_range) => patch({ time_range })} /></div>
    </div>
    <div class="statistics-ha-grid statistics-summary-grid">
        <HaCheckboxGroup label={$_('page.screen.statisticTypes')} options={statisticOptions} value={types} onchange={(stat_types) => patch({ stat_types })} />
        <div class="card-field-range" class:invalid-y-axis={invalidYAxisRange}>
            <HaTextField label={$_('page.screen.yAxisMinimum')} type="number" step="any" maxlength={20} value={value.min_y_axis} invalid={invalidYAxisRange && activeYAxisField === 'min_y_axis'} onfocus={() => { activeYAxisField = 'min_y_axis'; }} oninput={(event) => updateYAxis('min_y_axis', event.currentTarget)} />
            <HaTextField label={$_('page.screen.yAxisMaximum')} type="number" step="any" maxlength={20} value={value.max_y_axis} invalid={invalidYAxisRange && activeYAxisField === 'max_y_axis'} onfocus={() => { activeYAxisField = 'max_y_axis'; }} oninput={(event) => updateYAxis('max_y_axis', event.currentTarget)} />
        </div>
    </div>
    {#if entries.length > 1 && units.length > 1}<HaRadioGroup label={$_('page.screen.unit')} options={unitOptions} value={value.unit} onchange={(unit) => patch({ unit })} />{/if}
    <section class="card-field"><span>{$_('page.screen.statisticsEntities')} ({entries.length}/{MAX_STATISTIC_ENTITIES})</span>
        {#if $statisticMetadata.error && !$statisticMetadata.metadata}<div role="status"><span>{$_('page.screen.statisticsLoadFailed')}</span></div>{/if}
        {#each entries as entry (statisticEntityId(entry))}
            {@const id = statisticEntityId(entry)}
            {@const details = typeof entry === 'string' ? { name: undefined, color: undefined } : entry}
            <EntitySearchDropdown id={`statistics-entity-${id}`} value={id} compact={true} displayName={details.name} showClearIcon={false} placement="top" mobileMenuBoundary=".entity-settings-dialog-content"
                ariaLabel={$_('page.screen.replaceStatisticEntity')} searchPlaceholder={$_('page.screen.searchEntity')} noOptionsText={$_('page.screen.noEntities')}
                filterEntity={(candidate) => canSelectStatisticEntity(candidate.id, value, metadata, id)} editLabel={$_('page.screen.editStatistic')} removeLabel={$_('page.screen.removeStatisticEntity')}
                editDisabled={true} onedit={() => { editingStatistic = editingStatistic === id ? '' : id; }}
                onremove={() => removeEntity(id)}
                onchange={(next) => { onchange(replaceStatisticEntity(value, id, next, $haRegistryStore.statesById, metadata)); if (editingStatistic === id) editingStatistic = next; }} />
            {#if editingStatistic === id}
                <div class="statistic-detail-fields">
                    <label class="card-field"><span>{$_('page.screen.statisticName')}</span><input value={details.name ?? ''} placeholder={getHassEntityPresentation(id, $haRegistryStore).displayName} oninput={(event) => onchange(updateStatisticDetails(value, id, { name: event.currentTarget.value }))} /></label>
                    <label class="card-field"><span>{$_('page.screen.statisticColor')}</span><select value={details.color ?? ''} onchange={(event) => onchange(updateStatisticDetails(value, id, { color: event.currentTarget.value }))}>
                        <option value="">{$_('page.screen.statisticColorDefault')}</option>
                        {#each ['primary', 'warning', 'danger', 'info', 'success'] as color (color)}<option value={color}>{$_(`page.screen.statisticColors.${color}`)}</option>{/each}
                    </select></label>
                </div>
            {/if}
        {/each}
        {#if entries.length < MAX_STATISTIC_ENTITIES}<EntitySearchDropdown id="statistics-add-entity" value="" resetAfterSelect={true} compact={true} emptyLabel={$_('page.screen.addStatisticEntity')} showClearIcon={false} placement="top" mobileMenuBoundary=".entity-settings-dialog-content"
            ariaLabel={$_('page.screen.addStatisticEntity')} searchPlaceholder={$_('page.screen.searchEntity')} noOptionsText={$_('page.screen.noEntities')}
            filterEntity={(candidate) => canSelectStatisticEntity(candidate.id, value, metadata)} onchange={(id) => { if (id) onchange(addStatisticEntity(value, id, $haRegistryStore.statesById, metadata, previousStatisticTypes)); }} />{/if}
    </section>
</div>

<style lang="scss">
    @use './cardEditorFields' as fields;
    @use './statisticsEditor';

    .invalid-y-axis :global(.ha-text-field.invalid) {
        outline:2px solid var(--bs-danger);
        outline-offset:-1px;
        background:color-mix(in srgb, var(--bs-danger) 10%, var(--entity-field-bg, var(--bs-body-bg)));
    }
    .invalid-y-axis :global(.ha-text-field.invalid input) { color:var(--bs-danger); }
</style>
