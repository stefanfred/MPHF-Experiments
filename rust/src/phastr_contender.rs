use std::hint::black_box;
use std::os::raw::c_char;
use std::slice;

use dsi_progress_logger::no_logs;
use mem_dbg_04::{MemSize, SizeFlags};
use sux::bits::BitFieldVec;
use sux::func::{PHastR, PHastRBuilder};
use sux::traits::TryIntoUnaligned;

type Bfv = BitFieldVec<Box<[usize]>>;
type Aligned = PHastR<[u8], Bfv>;

/// PHastR (sux) on byte-string keys; the seed storage is u8 (up to 8 bits per seed), a BitFieldVec (aligned reads)
/// or a BitFieldVec with unaligned reads.
pub enum PHastRVariant {
    U8(PHastR<[u8], Box<[u8]>>),
    Bfv(Aligned),
    Bfvu(<Aligned as TryIntoUnaligned>::Unaligned),
    None,
}

#[no_mangle]
pub extern "C" fn createPhastRStruct() -> *mut PHastRVariant {
    Box::into_raw(Box::new(PHastRVariant::None))
}

/// storage: 0 = u8, 1 = BitFieldVec, 2 = BitFieldVec with unaligned reads
#[no_mangle]
pub extern "C" fn constructPhastR(struct_ptr: *mut PHastRVariant, keys_ptr: *const Box<[Box<[u8]>]>,
                                  bits_per_seed: u32, log2_slice_len: u32, bucket_size100: u32, log2_layouts: u32,
                                  storage: u8) {
    let f = unsafe { &mut *struct_ptr };
    let keys = unsafe { &*keys_ptr };
    let builder = PHastRBuilder::default()
        .seed_bits(bits_per_seed)
        .log2_slice_len(log2_slice_len)
        .bucket_size(bucket_size100 as f64 / 100.0)
        .log2_layouts(log2_layouts);
    *f = match storage {
        0 => PHastRVariant::U8(PHastR::try_par_new_with_builder(&keys[..], builder, no_logs![]).unwrap()),
        1 => PHastRVariant::Bfv(PHastR::try_par_new_with_builder(&keys[..], builder, no_logs![]).unwrap()),
        _ => {
            let aligned: Aligned = PHastR::try_par_new_with_builder(&keys[..], builder, no_logs![]).unwrap();
            PHastRVariant::Bfvu(aligned.try_into_unaligned().unwrap())
        }
    }
}

#[no_mangle]
pub extern "C" fn queryPhastR(struct_ptr: *const PHastRVariant, key_c_s: *const c_char, length: usize) -> u64 {
    let key = unsafe { slice::from_raw_parts(key_c_s as *const u8, length) };
    match unsafe { &*struct_ptr } {
        PHastRVariant::U8(function) => function.get(key) as u64,
        PHastRVariant::Bfv(function) => function.get(key) as u64,
        PHastRVariant::Bfvu(function) => function.get(key) as u64,
        PHastRVariant::None => panic!("PHastR not constructed yet"),
    }
}

#[no_mangle]
pub extern "C" fn queryPhastRAll(struct_ptr: *const PHastRVariant, keys_ptr: *const Box<[Box<[u8]>]>) {
    let keys = unsafe { &*keys_ptr };
    match unsafe { &*struct_ptr } {
        PHastRVariant::U8(function) => for key in keys.iter() { black_box(function.get(key.as_ref())); },
        PHastRVariant::Bfv(function) => for key in keys.iter() { black_box(function.get(key.as_ref())); },
        PHastRVariant::Bfvu(function) => for key in keys.iter() { black_box(function.get(key.as_ref())); },
        PHastRVariant::None => panic!("PHastR not constructed yet"),
    }
}

#[no_mangle]
pub extern "C" fn sizePhastR(struct_ptr: *const PHastRVariant) -> usize {
    match unsafe { &*struct_ptr } {
        PHastRVariant::U8(function) => function.mem_size(SizeFlags::default()),
        PHastRVariant::Bfv(function) => function.mem_size(SizeFlags::default()),
        PHastRVariant::Bfvu(function) => function.mem_size(SizeFlags::default()),
        PHastRVariant::None => panic!("PHastR not constructed yet"),
    }
}

#[no_mangle]
pub extern "C" fn destroyPhastRStruct(struct_instance: *mut PHastRVariant) {
    unsafe { let _ = Box::from_raw(struct_instance); }
}
