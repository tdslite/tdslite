# ClusterFuzzLite build image for the fuzz targets in tests/fuzz.
FROM gcr.io/oss-fuzz-base/base-builder
RUN apt-get update && apt-get install -y --no-install-recommends zip
COPY . $SRC/tdslite
WORKDIR $SRC/tdslite
COPY .clusterfuzzlite/build.sh $SRC/
