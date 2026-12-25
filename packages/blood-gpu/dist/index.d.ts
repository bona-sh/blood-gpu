export interface NativePaths {
  readonly platform: "darwin-arm64";
  readonly binPath: string;
  readonly libDir: string;
  readonly dylibPath: string;
  readonly includeDir: string;
  readonly webgpuHeaderPath: string;
  readonly wgpuHeaderPath: string;
}

export interface WgslCompileInput {
  readonly id?: string;
  readonly wgsl: string;
}

export interface WgslCompileResult {
  readonly id: string;
  readonly ok: boolean;
  readonly msl: string;
  readonly spv: Uint32Array;
  readonly hlsl: string;
  readonly glsl: string;
  readonly wgsl: string;
  readonly spvValid: boolean;
  readonly mslBytes: number;
  readonly spvWords: number;
  readonly hlslBytes: number;
  readonly glslBytes: number;
  readonly refused: readonly string[];
  readonly error?: string;
}

export interface LiveMetalDiffResult {
  readonly ok: boolean;
  readonly adapter: string;
  readonly saxpy: {
    readonly n: number;
    readonly verified: boolean;
    readonly max_abs_err: number;
    readonly median_ms: number;
    readonly gb_s: number;
  };
  readonly triangle: {
    readonly width: number;
    readonly height: number;
    readonly verified: boolean;
    readonly center: readonly [number, number, number, number];
    readonly corner: readonly [number, number, number, number];
    readonly fnv1a: string;
    readonly median_ms: number;
    readonly fps: number;
  };
}

export interface NagaBenchSummary {
  readonly ok: boolean;
  readonly corpus_shaders: number;
  readonly failed_shaders: number;
  readonly four_backend_shaders: number;
  readonly iterations_per_shader: number;
  readonly total_input_bytes: number;
  readonly parse_validate_us_per_shader: number;
  readonly parse_validate_mb_per_sec: number;
  readonly wgsl_to_msl_us_per_shader: number;
  readonly wgsl_to_msl_mb_per_sec: number;
  readonly full_4backend_us_per_shader: number;
  readonly full_4backend_mb_per_sec: number;
}

export declare function resolveNativePaths(): Promise<NativePaths | null>;
export declare function compileWgsl(
  wgsl: string,
  options?: { readonly id?: string }
): Promise<WgslCompileResult>;
export declare function compileWgslBatch(
  items: readonly WgslCompileInput[]
): Promise<WgslCompileResult[]>;
export declare function runLiveMetalDiff(): Promise<LiveMetalDiffResult>;
export declare function benchNaga(iterations?: number): Promise<NagaBenchSummary>;
