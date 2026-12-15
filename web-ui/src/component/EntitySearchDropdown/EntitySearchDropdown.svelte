<script lang="ts">
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import DropDown from '@/component/Dropdown/DropDown.svelte';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { haRegistryStore, haRegistryTreeStore } from '@/stores/haRegistry';
    import { searchScreenEntities } from '@/hooks/useScreenConfiguration';
    import type { IHassRegistryTreeEntity } from '@/types/haRegistry';
    import type { TEntityPickerMode } from '@/hooks/useScreenConfiguration';

    interface Props {
        id: string;
        value: string;
        ariaLabel: string;
        searchPlaceholder: string;
        noOptionsText: string;
        emptyLabel?: string;
        resetAfterSelect?: boolean;
        variant?: TEntityPickerMode;
        showClearIcon?: boolean;
        compact?: boolean;
        displayName?: string;
        placement?: 'top' | 'bottom';
        mobileMenuBoundary?: string;
        onremove?: () => void;
        onedit?: () => void;
        editDisabled?: boolean;
        removeLabel?: string;
        editLabel?: string;
        filterEntity?: (entity: IHassRegistryTreeEntity) => boolean;
        onchange: (value: string, previousValue?: string) => void;
    }

    let {
        id,
        value = $bindable(''),
        ariaLabel,
        searchPlaceholder,
        noOptionsText,
        emptyLabel = '',
        resetAfterSelect = false,
        variant = 'entity',
        showClearIcon = true,
        compact = false,
        displayName,
        placement = 'bottom',
        mobileMenuBoundary,
        onremove,
        onedit,
        editDisabled = false,
        removeLabel = '',
        editLabel = '',
        filterEntity,
        onchange,
    }: Props = $props();
    let query = $state('');

    const options = $derived.by(() => {
        void $haRegistryTreeStore;
        return searchScreenEntities(query)
            .filter(({ entity }) => filterEntity?.(entity) ?? true)
            .map(({ entity, displayName }) => ({ label: displayName, value: entity.id }));
    });

    function entityDisplay(entityId: string) {
        return getHassEntityPresentation(entityId, $haRegistryStore, { variant });
    }

</script>

<div class="entity-search-dropdown" class:compact class:empty={!value} class:has-remove={Boolean(onremove)} class:has-edit={Boolean(onedit)}>
<DropDown
    {id}
    bind:value
    {options}
    searchable={true}
    searchInMenu={true}
    bind:searchValue={query}
    {searchPlaceholder}
    {noOptionsText}
    {ariaLabel}
    {placement}
    {mobileMenuBoundary}
    onchange={(nextValue, previousValue) => {
        query = '';
        onchange(nextValue, previousValue);
        if (resetAfterSelect) value = '';
    }}
>
    <span class="entity-search-trigger">
        {#if value}<SvgIcon name={entityDisplay(value).icon} />{/if}
        {#if value}<span class="entity-search-trigger-copy">
            <strong>{displayName || entityDisplay(value).displayName}</strong>
            {#if !compact}<small>{entityDisplay(value).context}</small>{/if}
        </span>{:else}<span class="entity-search-empty">{emptyLabel}</span>{/if}
        {#if showClearIcon}<SvgIcon name="mdi:close" />{/if}
        <span class="entity-search-arrow" aria-hidden="true"><SvgIcon name="mdi:menu-down" /></span>
    </span>
    {#snippet optionSnippet(option)}
        {@const presentation = entityDisplay(String(option.value))}
        {@const domain = String(option.value).split('.', 1)[0] ?? ''}
        {@const entityCategory = $haRegistryStore.domainTranslations[`component.${domain}.title`] ?? domain}
        <SvgIcon name={presentation.icon} />
        <span class="entity-search-option-copy">
            <strong>{presentation.displayName}</strong>
            <small>{presentation.context || option.value}</small>
        </span>
        <span class="entity-search-option-category">{entityCategory}</span>
    {/snippet}
</DropDown>
{#if onedit}<button class="entity-row-action edit" type="button" disabled={editDisabled} aria-label={editLabel} title={editLabel} onclick={onedit}><SvgIcon name="mdi:pencil" /></button>{/if}
{#if onremove}<button class="entity-row-action remove" type="button" aria-label={removeLabel} title={removeLabel} onclick={onremove}><SvgIcon name="mdi:close" /></button>{/if}
</div>

<style lang="scss">
    .entity-search-dropdown { position:relative; width:100%; min-width:0; }
    .entity-search-dropdown :global(.dropdown) {
        width: 100%;
        min-width: 0;
    }
    .entity-search-dropdown :global(.dropdown-menu) {
        max-width: 100%;
        max-height: 18rem;
        overflow-y: auto;
        border-radius: 0.625rem;
    }
    .entity-search-dropdown :global(.dropdown-menu) {
        background: var(--body-inner-level-2);
    }
    .entity-search-dropdown :global(.custom-searchable-trigger) {
        min-height: 3.5rem;
    }
    .entity-search-dropdown :global(.searchable-trigger) {
        width: calc(100% - 1.5rem);
        min-height: 2.375rem;
        margin: 0.75rem 0.75rem 0.625rem;
        padding-inline: 0.75rem;
        border: 0.0625rem solid var(--bs-border-color);
        border-radius: 0.625rem;
        background: transparent;
    }
    .entity-search-dropdown :global(.searchable-trigger > .sf-icon) {
        flex: 0 0 auto;
        color: var(--bs-body-color);
        font-size: 1.25rem;
    }
    .entity-search-dropdown :global(.entity-search-trigger) {
        display: grid;
        width: 100%;
        min-height: 3.5rem;
        min-width: 0;
        padding: 0.5rem 0.75rem;
        align-items: center;
        grid-template-columns: 1.25rem minmax(0, 1fr) 1rem 0.75rem;
        gap: 0.625rem;
        border-bottom: 0.0625rem solid var(--bs-secondary-color);
        border-radius: 0.5rem 0.5rem 0 0;
        background: var(--entity-field-bg, var(--body-inner-level-2));
    }
    .entity-search-dropdown :global(.entity-search-trigger > .sf-icon:first-child) {
        color: var(--bs-secondary-color);
        font-size: 1.25rem;
    }
    .entity-search-dropdown :global(.entity-search-trigger-copy) {
        display: flex;
        min-width: 0;
        flex-direction: column;
    }
    .entity-search-dropdown :global(.entity-search-trigger-copy strong),
    .entity-search-dropdown :global(.entity-search-trigger-copy small) {
        overflow: hidden;
        text-overflow: ellipsis;
        white-space: nowrap;
    }
    .entity-search-dropdown :global(.entity-search-trigger-copy strong) {
        font-size: 0.875rem;
        font-weight: 400;
        line-height: 1.25rem;
    }
    .entity-search-dropdown :global(.entity-search-trigger-copy small) {
        color: var(--bs-secondary-color);
        font-size: 0.75rem;
        line-height: 1.125rem;
    }
    .entity-search-dropdown :global(.entity-search-trigger > .sf-icon:nth-last-child(2)) {
        color: var(--bs-secondary-color);
        font-size: 1rem;
    }
    .entity-search-dropdown :global(.dropdown-item) {
        display: flex;
        min-height: 4rem;
        padding: 0.625rem 0.75rem;
        align-items: center;
        gap: 0.75rem;
        border-bottom: 0.0625rem solid var(--bs-border-color);
        color: inherit;
    }
    .entity-search-dropdown :global(.dropdown-item:hover),
    .entity-search-dropdown :global(.dropdown-item.active),
    .entity-search-dropdown :global(.dropdown-item:active) {
        background: var(--web-10, rgba(1, 119, 253, 0.1));
        color: var(--bs-body-color);
    }
    .entity-search-dropdown :global(.dropdown-item > .sf-icon) {
        width: 1.25rem;
        flex: 0 0 auto;
        justify-content: center;
        color: var(--bs-secondary-color);
        font-size: 1.25rem;
    }
    .entity-search-dropdown :global(.entity-search-option-copy) {
        display: flex;
        min-width: 0;
        flex: 1 1 auto;
        flex-direction: column;
        gap: 0.125rem;
    }
    .entity-search-dropdown :global(.entity-search-option-copy strong),
    .entity-search-dropdown :global(.entity-search-option-copy small) {
        overflow: hidden;
        text-overflow: ellipsis;
        white-space: nowrap;
        font-weight: 400;
    }
    .entity-search-dropdown :global(.entity-search-option-copy small),
    .entity-search-dropdown :global(.entity-search-option-category) {
        color: var(--bs-secondary-color);
        font-size: 0.75rem;
    }
    .entity-search-dropdown :global(.entity-search-option-category) {
        flex: 0 0 auto;
    }

    .entity-search-arrow { display:inline-flex; justify-content:center; color:var(--secondary-text-color, var(--body-text-color-grey, var(--bs-secondary-color))); }
    .entity-search-arrow :global(.sf-icon) { font-size:1.25rem; }
    .entity-search-dropdown.compact :global(.entity-search-trigger) { display:flex; padding-right:2rem; }
    .entity-search-dropdown.compact :global(.entity-search-trigger-copy) { flex:1; }
    .entity-search-dropdown.compact :global(.entity-search-arrow) { position:absolute; right:0.75rem; }
    .entity-search-dropdown.empty :global(.entity-search-trigger) { display:flex; }
    .entity-search-dropdown.has-remove :global(.entity-search-trigger) { grid-template-columns:1.25rem minmax(0,1fr); padding-right:4.25rem; }
    .entity-search-dropdown.has-remove :global(.entity-search-arrow) { position:absolute; right:0.75rem; }
    .entity-search-dropdown.has-edit :global(.entity-search-trigger) { padding-right:6.5rem; }
    .entity-search-empty { flex:1; min-width:0; color:var(--bs-secondary-color); }
    .entity-row-action { position:absolute; top:0; display:grid; height:3.5rem; width:2.25rem; padding:0; place-items:center; border:0; background:transparent; color:var(--bs-secondary-color); font-size:1.25rem; }
    .entity-row-action.remove { right:1.75rem; }
    .entity-row-action.edit { right:4rem; }
    .entity-row-action.edit:disabled { cursor:default; }
</style>
