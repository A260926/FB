use crate::Coord;
use crate::GeoFloat;

use std::sync::Arc;

#[derive(Debug, Clone)]
pub(crate) struct Segment<F: GeoFloat + rstar::RTreeNum> {
    pub edge_idx: usize,
    pub segment_idx: usize,
    coords: Arc<[Coord<F>]>,
}

impl<F> Segment<F>
where
    F: GeoFloat + rstar::RTreeNum,
{
    pub fn new(edge_idx: usize, segment_idx: usize, coords: Arc<[Coord<F>]>) -> Self {
        Self {
            edge_idx,
            segment_idx,
            coords,
        }
    }

    pub fn start(&self) -> &Coord<F> {
        &self.coords[self.segment_idx]
    }

    pub fn end(&self) -> &Coord<F> {
        &self.coords[self.segment_idx + 1]
    }
}

impl<F> rstar::RTreeObject for Segment<F>
where
    F: GeoFloat + rstar::RTreeNum,
{
    type Envelope = rstar::AABB<Coord<F>>;

    fn envelope(&self) -> Self::Envelope {
        rstar::AABB::from_corners(
            self.coords[self.segment_idx],
            self.coords[self.segment_idx + 1],
        )
    }
}
