@group(0) @binding(0) var<storage, read> input: array<u32>;
@group(0) @binding(1) var<storage, read_write> output: array<u32>;

var<private> next: u32;

fn put(v: u32) {
    output[next] = v;
    next++;
}

@compute @workgroup_size(1)
fn main() {
    let a = input[69];
    put((((57u + (((54u + (((51u + (((48u + (((45u + (((42u + (((39u + (((36u + (((33u + (((30u + (((27u + (((24u + (((21u + (((18u + (((15u + (((12u + (((9u + (((6u + (((3u + (((0u + a) * 2u) ^ 3u)) + 5u) * 6u)) | 8u) + 9u)) ^ 11u) | 12u)) * 14u) ^ 15u)) + 17u) * 18u)) | 20u) + 21u)) ^ 23u) | 24u)) * 26u) ^ 27u)) + 29u) * 30u)) | 32u) + 33u)) ^ 35u) | 36u)) * 38u) ^ 39u)) + 41u) * 42u)) | 44u) + 45u)) ^ 47u) | 48u)) * 50u) ^ 51u)) + 53u) * 54u)) | 56u) + 57u)) ^ 59u) | 60u));
    var n = 0u;
    if a > 0u {
        if a > 1u {
            if a > 2u {
                if a > 3u {
                    if a > 4u {
                        if a > 0u {
                            if a > 1u {
                                if a > 2u {
                                    if a > 3u {
                                        if a > 4u {
                                            if a > 0u {
                                                if a > 1u {
                                                    if a > 2u {
                                                        if a > 3u {
                                                            if a > 4u {
                                                                if a > 0u {
                                                                    if a > 1u {
                                                                        if a > 2u {
                                                                            if a > 3u {
                                                                                if a > 4u {
                                                                                    if a > 0u {
                                                                                        if a > 1u {
                                                                                            if a > 2u {
                                                                                                if a > 3u {
                                                                                                    if a > 4u {
                                                                                                        if a > 0u {
                                                                                                            if a > 1u {
                                                                                                                if a > 2u {
                                                                                                                    if a > 3u {
                                                                                                                        if a > 4u {
                                                                                                                            if a > 0u {
                                                                                                                                if a > 1u {
                                                                                                                                    if a > 2u {
                                                                                                                                        if a > 3u {
                                                                                                                                            if a > 4u {
                                                                                                                                                if a > 0u {
                                                                                                                                                    if a > 1u {
                                                                                                                                                        if a > 2u {
                                                                                                                                                            if a > 3u {
                                                                                                                                                                if a > 4u {
                                                                                                                                                                    n = a * 11u;
                                                                                                                                                                }
                                                                                                                                                            }
                                                                                                                                                        }
                                                                                                                                                    }
                                                                                                                                                }
                                                                                                                                            }
                                                                                                                                        }
                                                                                                                                    }
                                                                                                                                }
                                                                                                                            }
                                                                                                                        }
                                                                                                                    }
                                                                                                                }
                                                                                                            }
                                                                                                        }
                                                                                                    }
                                                                                                }
                                                                                            }
                                                                                        }
                                                                                    }
                                                                                }
                                                                            }
                                                                        }
                                                                    }
                                                                }
                                                            }
                                                        }
                                                    }
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    put(n);
    put(a + 1u * a + 2u * a + 3u * a + 4u * a + 5u * a + 6u * a + 7u * a + 8u * a + 9u * a + 10u * a + 11u * a + 12u * a + 13u * a + 14u * a + 15u * a + 16u * a + 17u * a + 18u * a + 19u * a + 20u * a + 21u * a + 22u * a + 23u * a + 24u * a + 25u * a + 26u * a + 27u * a + 28u * a + 29u * a + 30u * a + 31u * a + 32u * a + 33u * a + 34u * a + 35u * a + 36u * a + 37u * a + 38u * a + 39u * a + 40u * a + 41u * a + 42u * a + 43u * a + 44u * a + 45u * a + 46u * a + 47u * a + 48u * a + 49u * a + 50u * a + 51u * a + 52u * a + 53u * a + 54u * a + 55u * a + 56u * a + 57u * a + 58u * a + 59u * a + 60u * a + 61u * a + 62u * a + 63u * a + 64u * a + 65u * a + 66u * a + 67u * a + 68u * a + 69u * a + 70u * a + 71u * a + 72u * a + 73u * a + 74u * a + 75u * a + 76u * a + 77u * a + 78u * a + 79u * a);
}
