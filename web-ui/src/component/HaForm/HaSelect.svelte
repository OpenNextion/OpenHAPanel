<script lang="ts" generics="T extends string">
    import { _ } from 'svelte-i18n';
    import DropDown from '@/component/Dropdown/DropDown.svelte';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import type { HaChoiceOption } from './types';

    interface Props {
        label: string;
        options: readonly HaChoiceOption<T>[];
        value?: T;
        placeholder?: string;
        disabled?: boolean;
        searchable?: boolean;
        searchPlaceholder?: string;
        noOptionsText?: string;
        onchange: (value: T) => void;
    }
    let { label, options, value, placeholder = '', disabled = false, searchable = false, searchPlaceholder = '', noOptionsText = '', onchange }: Props = $props();
    const componentId = $props.id();
    let query = $state('');
    const selected = $derived(options.find((option) => option.value === value));
    const filteredOptions = $derived(options.filter((option) => !searchable || option.label.toLocaleLowerCase().includes(query.trim().toLocaleLowerCase())));
</script>

<div class="ha-select" class:has-value={Boolean(selected || placeholder)} class:disabled>
    <DropDown id={`${componentId}-select`} {value} options={filteredOptions} {disabled} ariaLabel={selected ? `${label}: ${selected.label}` : label}
        searchable={true} searchInMenu={true} showSearchInput={searchable} keyboardNavigation={true}
        bind:searchValue={query} searchPlaceholder={searchPlaceholder || $_('common.search')} noOptionsText={noOptionsText || $_('common.noOptions')}
        onchange={(next) => { query = ''; onchange(next as T); }}>
        <span class="select-control">
            <span class="select-copy">
                <span class="select-label">{label}</span>
                {#if selected || placeholder}<span class="select-value">{selected?.label ?? placeholder}</span>{/if}
            </span>
            <span class="select-arrow" aria-hidden="true"><SvgIcon name="mdi:menu-down" /></span>
        </span>
    </DropDown>
</div>

<style lang="scss">
    .ha-select { --dropdown-focus-color:var(--ha-form-accent-color); width:100%; min-width:0; color:var(--bs-body-color); font-size:0.875rem; }
    .ha-select :global(.dropdown) { width:100%; min-width:0; }
    .ha-select :global(.custom-searchable-trigger) { display:block; min-height:0; border-radius:0.25rem 0.25rem 0 0; font:inherit; }
    .select-control { position:relative; display:flex; width:100%; min-width:0; min-height:3.5rem; padding:0.5rem 0.75rem; align-items:center; gap:0.75rem; border-bottom:1px solid var(--body-text-color-grey, var(--bs-secondary-color)); border-radius:0.25rem 0.25rem 0 0; background:var(--entity-field-bg, var(--bs-body-bg)); }
    .select-copy { display:flex; min-width:0; flex:1; flex-direction:column; }
    .select-label { color:var(--body-text-color-grey, var(--bs-secondary-color)); line-height:1.25rem; }
    .has-value .select-label { font-size:0.75rem; line-height:1rem; }
    .select-value { line-height:1.5rem; }
    .select-label,.select-value { overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
    .select-arrow { display:inline-flex; flex:0 0 auto; color:var(--secondary-text-color, var(--body-text-color-grey, var(--bs-secondary-color))); font-size:1.25rem; }
    .select-control::after { position:absolute; inset-inline:0; bottom:-1px; height:2px; background:var(--ha-form-accent-color); content:''; transform:scaleX(0); }
    .ha-select :global(.custom-searchable-trigger:focus-visible) { outline:0; }
    :global(.custom-searchable-trigger:focus-visible) .select-control::after,
    :global(.custom-searchable-trigger[aria-expanded='true']) .select-control::after { transform:scaleX(1); }
    :global(.custom-searchable-trigger:focus-visible) .select-label,
    :global(.custom-searchable-trigger[aria-expanded='true']) .select-label { color:var(--ha-form-accent-color); }
    .ha-select :global(.dropdown.search-in-menu .dropdown-menu) { min-width:0; max-width:100%; max-height:18rem; padding:0.25rem 0; border:1px solid var(--bs-border-color); border-radius:0.5rem; background:var(--body-inner-level-2); color:var(--bs-body-color); box-shadow:var(--bs-box-shadow); }
    .ha-select :global(.dropdown-item) { min-height:3rem; padding:0.75rem 1rem; overflow:hidden; color:inherit; font-size:0.875rem; line-height:1.5rem; text-overflow:ellipsis; white-space:nowrap; }
    .ha-select :global(.dropdown-item.active),
    .ha-select :global(.dropdown-item:not(.disabled):hover),
    .ha-select :global(.dropdown-item:focus-visible) { background:var(--setting-row-active-bg); color:var(--bs-body-color); }
    .ha-select :global(.dropdown-item:focus-visible) { outline:2px solid var(--ha-form-accent-color); outline-offset:-2px; }
    .ha-select :global(.dropdown-item.disabled) { opacity:0.45; cursor:default; }
    .ha-select :global(.dropdown-search-field input) { font-size:0.875rem; }
</style>
