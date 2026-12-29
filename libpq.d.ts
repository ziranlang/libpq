// Generated from the ZX01 image descriptor table.
export declare function PQenv2encoding(): number;

export declare function pg_valid_server_encoding_id(arg0: number): number | null;

export declare function pg_encoding_to_char(arg0: number): string | null;

export declare function pg_valid_server_encoding(arg0: string): number | null;

export declare function pg_char_to_encoding(arg0: string): number | null;

export declare function PQescapeString(arg0: string): string | null;

export declare function PQdsplen(arg0: string, arg1: number): number | null;

export declare function PQmblenBounded(arg0: string, arg1: number): number | null;

export declare function PQmblen(arg0: string, arg1: number): number | null;

export declare function PQunescapeBytea(arg0: string): number[] | null;

export declare function PQescapeBytea(arg0: number[]): string | null;
