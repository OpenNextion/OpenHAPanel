<script lang="ts">
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
</script>

<span class="date-arrows" aria-hidden="true">
    <span class="date-arrow previous"><SvgIcon name="arrowRight.svg" /></span>
    <span class="date-arrow"><SvgIcon name="arrowRight.svg" /></span>
</span>

<style>
    .date-arrows { display:inline-flex; flex:0 0 auto; align-items:center; gap:0.75rem; }
    .date-arrow { display:inline-flex; width:1rem; height:1rem; flex:0 0 auto; align-items:center; justify-content:center; line-height:1; }
    .date-arrow.previous :global(.sf-icon) { transform:rotate(180deg); }
</style>
