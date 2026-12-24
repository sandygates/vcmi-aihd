export const NODE_HIT_RADIUS = 9;

export function distance(left, right) {
  return Math.hypot(left.x - right.x, left.y - right.y);
}

export function pointInPolygon(point, polygon) {
  let inside = false;
  for (
    let index = 0, previous = polygon.length - 1;
    index < polygon.length;
    previous = index++
  ) {
    const currentPoint = polygon[index];
    const previousPoint = polygon[previous];
    const intersects =
      currentPoint.y > point.y !== previousPoint.y > point.y
      && point.x
        < ((previousPoint.x - currentPoint.x) * (point.y - currentPoint.y))
            / (previousPoint.y - currentPoint.y)
          + currentPoint.x;
    if (intersects) {
      inside = !inside;
    }
  }
  return inside;
}

export function nearestNode(paths, point, viewZoom) {
  const radius = NODE_HIT_RADIUS / Math.max(viewZoom, 0.01);
  for (let pathIndex = paths.length - 1; pathIndex >= 0; --pathIndex) {
    const path = paths[pathIndex];
    for (let pointIndex = 0; pointIndex < path.points.length; ++pointIndex) {
      if (distance(point, path.points[pointIndex]) <= radius) {
        return { pathIndex, pointIndex };
      }
    }
  }
  return null;
}

export function nearestSegment(paths, point, viewZoom) {
  const radius = 7 / Math.max(viewZoom, 0.01);
  let nearest = null;
  paths.forEach((path, pathIndex) => {
    if (path.points.length < 2) {
      return;
    }
    for (let pointIndex = 0; pointIndex < path.points.length; ++pointIndex) {
      const start = path.points[pointIndex];
      const end = path.points[(pointIndex + 1) % path.points.length];
      const dx = end.x - start.x;
      const dy = end.y - start.y;
      const lengthSquared = dx * dx + dy * dy;
      if (lengthSquared === 0) {
        continue;
      }
      const amount = Math.max(
        0,
        Math.min(
          1,
          ((point.x - start.x) * dx + (point.y - start.y) * dy) / lengthSquared
        )
      );
      const projected = { x: start.x + amount * dx, y: start.y + amount * dy };
      const candidateDistance = distance(point, projected);
      if (
        candidateDistance <= radius
        && (!nearest || candidateDistance < nearest.distance)
      ) {
        nearest = {
          pathIndex,
          pointIndex: pointIndex + 1,
          point: projected,
          distance: candidateDistance,
        };
      }
    }
  });
  return nearest;
}

export function pathAt(paths, point) {
  for (let index = paths.length - 1; index >= 0; --index) {
    if (
      paths[index].points.length >= 3
      && pointInPolygon(point, paths[index].points)
    ) {
      return index;
    }
  }
  return -1;
}
