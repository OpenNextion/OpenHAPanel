const dateOptions = { month: 'short', day: 'numeric' } as const;

/** Energy card dates have a fixed English format; timezone still comes from HA. */
export function formatEnergyDate(date: Date | number, timeZone?: string) {
    return new Intl.DateTimeFormat('en-US', { ...dateOptions, timeZone }).format(date);
}

export function formatEnergyDateTime(date: Date | number, timeZone: string) {
    return new Intl.DateTimeFormat('en-US', { ...dateOptions, timeZone, hour: '2-digit', minute: '2-digit', hourCycle: 'h23' }).format(date);
}
