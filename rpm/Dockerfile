ARG OS=fedora:45
FROM ${OS}

SHELL ["bash", "-euxvc"]

RUN dnf install -y rpm-build dnf-utils rpmdevtools git; \
    dnf install -y sudo git-lfs; \
    dnf clean all

COPY SPECS/darling.spec /darling.spec

# Bootstrap
RUN dnf builddep -y /darling.spec; \
    dnf clean all

RUN rm /darling.spec

RUN mkdir -p /root/rpmbuild/SOURCES

CMD bash -xv /src/rpm/build.bsh
